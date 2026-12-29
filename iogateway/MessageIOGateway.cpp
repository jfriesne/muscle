/* This file is Copyright 2000-2026 Meyer Sound Laboratories Inc.  See the included LICENSE.txt file for details. */

#include "iogateway/MessageIOGateway.h"
#include "reflector/StorageReflectConstants.h"  // for PR_COMMAND_PING, PR_RESULT_PONG
#include "dataio/TCPSocketDataIO.h"
#include "util/MiscUtilityFunctions.h"  // for GetInsecurePseudoRandomNumber32()

namespace muscle {

static const String PR_NAME_MESSAGE_REUSE_TAG = "_mrutag";

static Mutex _messageReuseTagMutex;  // we could do one Mutex per tag, but that seems excessive, so let's just use a single Mutex for all

class MessageReuseTag : public RefCountable
{
public:
   MessageReuseTag() {/* empty */}
   virtual ~MessageReuseTag() {/* empty */}

   ByteBufferRef * GetByteBufferForEncoding(uint32 encoding)
   {
      return muscleInRange(encoding, (uint32) MUSCLE_MESSAGE_ENCODING_DEFAULT, (uint32) (MUSCLE_MESSAGE_ENCODING_END_MARKER-1))
           ? &_cachedData[encoding-MUSCLE_MESSAGE_ENCODING_DEFAULT]
           : NULL;
   }

private:
   ByteBufferRef _cachedData[MUSCLE_MESSAGE_ENCODING_END_MARKER-MUSCLE_MESSAGE_ENCODING_DEFAULT]; // the first MessageIOGateway's flattened data will be cached here for potential reuse by other gateways
};
DECLARE_REFTYPES(MessageReuseTag);

bool IsMessageOptimizedForTransmissionToMultipleGateways(const MessageRef & msg)
{
   return ((msg())&&(msg()->HasName(PR_NAME_MESSAGE_REUSE_TAG, B_TAG_TYPE)));
}

status_t OptimizeMessageForTransmissionToMultipleGateways(const MessageRef & msg)
{
   if (msg() == NULL) return B_BAD_ARGUMENT;
   if (IsMessageOptimizedForTransmissionToMultipleGateways(msg)) return B_NO_ERROR;  // it's already tagged!
   return msg()->AddTag(PR_NAME_MESSAGE_REUSE_TAG, MessageReuseTagRef(new MessageReuseTag));
}

MessageIOGateway :: MessageIOGateway(int32 encoding)
   : _maxIncomingMessageSize(MUSCLE_NO_LIMIT)
   , _outgoingEncoding(encoding)
   , _sendCodec(NULL)
   , _recvCodec(NULL)
   , _syncPingCounter(0)
   , _pendingSyncPingCounter((uint32)-1)
{
   (void) _sendCodec;  // these are just here to avoid a "private field is not used"
   (void) _recvCodec;  // compiler-warning when -DMUSCLE_ENABLE_ZLIB_ENCODING isn't defined
}

MessageIOGateway :: ~MessageIOGateway()
{
#ifdef MUSCLE_ENABLE_ZLIB_ENCODING
   delete _sendCodec;
   delete _recvCodec;
#endif
}

// For this method, B_NO_ERROR means "keep sending", and B_ERROR means "stop sending for now", and isn't fatal to the stream
// If there is a fatal error in the stream it will call SetUnrecoverableErrorStatus() to indicate that.
status_t
MessageIOGateway ::
SendMoreData(uint32 & sentBytes, uint32 & maxBytes)
{
   TCHECKPOINT;

   const ByteBuffer * bb    = _sendBuffer._buffer();
   const uint32 attemptSize  = muscleMin(maxBytes, bb->GetNumBytes()-_sendBuffer._offset);
   const io_status_t numBytesSent = GetDataIO()() ? GetDataIO()()->Write(bb->GetBuffer()+_sendBuffer._offset, attemptSize) : io_status_t(B_BAD_OBJECT);
   if (numBytesSent.GetByteCount() >= 0)
   {
      maxBytes            -= numBytesSent.GetByteCount();
      sentBytes           += numBytesSent.GetByteCount();
      _sendBuffer._offset += numBytesSent.GetByteCount();
   }
   else SetUnrecoverableErrorStatus(numBytesSent.GetStatus() | B_IO_ERROR);

   const int32 nbs = numBytesSent.GetByteCount();
   return ((nbs < 0)||((uint32)nbs < attemptSize)) ? B_ERROR : B_NO_ERROR;
}

io_status_t
MessageIOGateway ::
DoOutputImplementation(uint32 maxBytes)
{
   TCHECKPOINT;

   const uint32 mtuSize = GetMaximumPacketSize();

   uint32 sentBytes = 0;
   while((maxBytes > 0)&&(GetUnrecoverableErrorStatus().IsOK()))
   {
      // First, make sure our outgoing byte-buffer has data.  If it doesn't, fill it with the next outgoing message.
      if (_sendBuffer._buffer() == NULL)
      {
         while(true)
         {
            MessageRef nextRef;
            if (PopNextOutgoingMessage(nextRef).IsError()) return io_status_t(sentBytes);  // nothing more to send, so we're done!
            if (nextRef())
            {
               bool movedPRL = false;
               if (mtuSize > 0)
               {
                  if (nextRef()->FindFlat(PR_NAME_PACKET_REMOTE_LOCATION, _nextPacketDest).IsOK())
                  {
                     // Temporarily move this field out before flattening the Message,
                     // since we don't want to send the destination IAP as part of the packet
                     MRETURN_ON_ERROR(nextRef()->MoveName(PR_NAME_PACKET_REMOTE_LOCATION, _scratchPacketMessage));
                     movedPRL = true;
                  }
                  else _nextPacketDest.Reset();
               }

               _sendBuffer._offset = 0;
               _sendBuffer._buffer = FlattenHeaderAndMessageAux(nextRef);

               // Restore the PR_NAME_PACKET_REMOTE_LOCATION field, since we're not supposed to be modifying any Messages
               if (movedPRL) (void) _scratchPacketMessage.MoveName(PR_NAME_PACKET_REMOTE_LOCATION, *nextRef());  // can't fail because we're only moving it back to where it originally was

               if (_sendBuffer._buffer() == NULL)
               {
                  SetUnrecoverableErrorStatus(_sendBuffer._buffer.GetStatus());
                  return _sendBuffer._buffer.GetStatus();
               }

#ifdef DELIBERATELY_INJECT_ERRORS_INTO_OUTGOING_MESSAGE_FOR_TESTING_ONLY_DONT_ENABLE_THIS_UNLESS_YOU_LIKE_CHAOS
 const uint32 hs = GetHeaderSize();
 const uint32 bs = _sendBuffer._buffer()->GetNumBytes() - hs;
 if (bs > 0)
 {
    uint32 start = GetInsecurePseudoRandomNumber32(bs);
    uint32 end   = (start+5)%bs;
    if (start > end) muscleSwap(start, end);
    printf("Bork! %u->%u\n", start, end);
    for (uint32 i=start; i<=end; i++) _sendBuffer._buffer()->GetBuffer()[i+hs] = (uint8) GetInsecurePseudoRandomNumber32(256);
 }
#endif

               break;  // now go on to the sending phase
            }
         }
         if (GetUnrecoverableErrorStatus().IsError()) break;  // in case our callbacks called SetUnrecoverableErrorStatus()
      }

      // At this point, _sendBuffer._buffer() is guaranteed not to be NULL!
      if (mtuSize > 0)
      {
         PacketDataIO * pdio = GetPacketDataIO();  // guaranteed non-NULL because (mtuSize > 0)
         const ByteBuffer * bb = _sendBuffer._buffer();
         const io_status_t numBytesSent = _nextPacketDest.IsValid()
                                        ? pdio->WriteTo(bb->GetBuffer(), bb->GetNumBytes(), _nextPacketDest)
                                        : pdio->Write(  bb->GetBuffer(), bb->GetNumBytes());
         if (numBytesSent.GetByteCount() > 0)
         {
            maxBytes   = (maxBytes>(uint32)numBytesSent.GetByteCount())?(maxBytes-numBytesSent.GetByteCount()):0;
            sentBytes += numBytesSent.GetByteCount();
            _sendBuffer.Reset();
         }
         else if (numBytesSent.GetByteCount() < 0) SetUnrecoverableErrorStatus(numBytesSent.GetStatus() | B_IO_ERROR);
         else break;
      }
      else
      {
         if (SendMoreData(sentBytes, maxBytes).IsError()) break;  // output buffer is temporarily full
         if (_sendBuffer._offset == _sendBuffer._buffer()->GetNumBytes()) _sendBuffer.Reset();
      }
   }
   return ((sentBytes == 0)&&(GetUnrecoverableErrorStatus().IsError())) ? io_status_t(GetUnrecoverableErrorStatus()) : io_status_t(sentBytes);
}

const ByteBufferRef &
MessageIOGateway ::
GetScratchReceiveBuffer()
{
   static const uint32 _scratchRecvBufferSizeBytes = 2048;  // seems like a reasonable upper limit for "small" Messages, no?
   if ((_scratchRecvBuffer() == NULL)||(_scratchRecvBuffer()->SetNumBytes(_scratchRecvBufferSizeBytes, false).IsError())) _scratchRecvBuffer = GetByteBufferFromPool(_scratchRecvBufferSizeBytes);  // demand-allocation
   return _scratchRecvBuffer;
}

void
MessageIOGateway ::
ForgetScratchReceiveBufferIfSubclassIsStillUsingIt()
{
   // If a subclass implementation of UnflattenHeaderAndMessage() retained a reference to _scratchRecvBuffer()
   // Then we need to not modify it anymore, or we'll mess up the data they are going to use later.  So we'll
   // forget about it here, and re-allocate a new one later when we next need it.
   if ((_scratchRecvBuffer())&&(_scratchRecvBuffer.IsRefPrivate() == false)) _scratchRecvBuffer.Reset();
}

io_status_t
MessageIOGateway ::
DoInputImplementation(AbstractGatewayMessageReceiver & receiver, uint32 maxBytes)
{
   TCHECKPOINT;

   const uint32 mtuSize = GetMaximumPacketSize();
   const uint32 hs      = GetHeaderSize();
   bool firstTime       = true;  // always go at least once, to avoid live-lock
   uint32 readBytes     = 0;
   while((maxBytes > 0)&&(GetUnrecoverableErrorStatus().IsOK())&&((firstTime)||(IsSuggestedTimeSliceExpired() == false)))
   {
      firstTime = false;

      if (mtuSize > 0)
      {
         // For UDP-style I/O, we'll read all header data and body data at once from a single packet
         if (_recvBuffer._buffer() == NULL)
         {
            ByteBufferRef scratchBuf = GetScratchReceiveBuffer();
            if (scratchBuf() == NULL) {SetUnrecoverableErrorStatus(B_OUT_OF_MEMORY); break;}  // out of memory?

            _recvBuffer._offset = 0;
            _recvBuffer._buffer = (mtuSize<=scratchBuf()->GetNumBytes()) ? std_move_if_available(scratchBuf) : GetByteBufferFromPool(mtuSize);
            if (_recvBuffer._buffer() == NULL) {SetUnrecoverableErrorStatus(B_OUT_OF_MEMORY); break;}  // out of memory?
         }

         IPAddressAndPort sourceIAP;
         const io_status_t numBytesRead = GetPacketDataIO()->ReadFrom(_recvBuffer._buffer()->GetBuffer(), mtuSize, sourceIAP);
              if (numBytesRead.IsError()) {SetUnrecoverableErrorStatus(numBytesRead.GetStatus()); break;}
         else if (numBytesRead.GetByteCount() > 0)
         {
            readBytes += numBytesRead.GetByteCount();
            maxBytes   = (maxBytes>(uint32)numBytesRead.GetByteCount())?(maxBytes-numBytesRead.GetByteCount()):0;
            _recvBuffer._buffer()->TruncateToLength(numBytesRead.GetByteCount());  // trim off any unused bytes

            MessageRef msg = UnflattenHeaderAndMessage(_recvBuffer._buffer);
            _recvBuffer.Reset();  // reset our state for the next one!
            ForgetScratchReceiveBufferIfSubclassIsStillUsingIt();

            if (msg())  // for UDP, unexpected data shouldn't be fatal
            {
               if (GetPacketRemoteLocationTaggingEnabled())
               {
                  if (sourceIAP.IsValid()) (void) msg()->ReplaceFlat(true, PR_NAME_PACKET_REMOTE_LOCATION, sourceIAP);
                                      else (void) msg()->RemoveName(PR_NAME_PACKET_REMOTE_LOCATION);  // paranoia
               }
               CallMessageReceivedFromGateway(receiver, msg);
            }
         }
         else break;
      }
      else
      {
         // For TCP-style I/O, we need to read the header first, and then the body, in as many steps as it takes
         if (_recvBuffer._buffer() == NULL)
         {
            ByteBufferRef scratchBuf = GetScratchReceiveBuffer();
            if (scratchBuf() == NULL) {SetUnrecoverableErrorStatus(B_OUT_OF_MEMORY); break;}  // out of memory?

            _recvBuffer._offset = 0;
            _recvBuffer._buffer = (hs<=scratchBuf()->GetNumBytes()) ? std_move_if_available(scratchBuf) : GetByteBufferFromPool(hs);
            if (_recvBuffer._buffer() == NULL) {SetUnrecoverableErrorStatus(B_OUT_OF_MEMORY); break;}  // out of memory?
         }

         ByteBuffer * bb = _recvBuffer._buffer();  // guaranteed not to be NULL, if we got here!
         if (_recvBuffer._offset < hs)
         {
            // We don't have the entire header yet, so try and read some more of it
            if (ReceiveMoreData(readBytes, maxBytes, hs).IsError()) break;
            if (_recvBuffer._offset >= hs)  // how about now?
            {
               // Now that we have the full header, parse it and allocate space for the message-body-bytes per its instructions
               uint32 bodySize = 0;
               const status_t bsRet = GetBodySize(bb->GetBuffer(), bodySize);
               if (bsRet.IsOK())
               {
                  if ((bodySize <= _maxIncomingMessageSize)&&(WillUnsignedAddOverflow(hs, bodySize) == false))
                  {
                     const uint32 availableBodyBytes = (bb->GetNumBytes() > hs) ? (bb->GetNumBytes()-hs) : 0;
                     if (bodySize <= availableBodyBytes) bb->TruncateToLength(hs+bodySize);  // trim off any extra space we don't need
                     else
                     {
                        // Oops, the Message body is greater than our buffer has bytes to store!  We're going to need a bigger buffer!
                        ByteBufferRef bigBuf = GetByteBufferFromPool(hs+bodySize);
                        if (bigBuf() == NULL) {SetUnrecoverableErrorStatus(B_OUT_OF_MEMORY); break;}
                        memcpy(bigBuf()->GetBuffer(), bb->GetBuffer(), hs);  // copy over the received header bytes to the big buffer now
                        _recvBuffer._buffer = bigBuf;
                        bb = bigBuf();
                     }
                  }
                  else
                  {
                     LogTime(MUSCLE_LOG_DEBUG, "MessageIOGateway %p:  bodySize " UINT32_FORMAT_SPEC " is out of range, limit is " UINT32_FORMAT_SPEC "\n", this, bodySize, _maxIncomingMessageSize);
                     SetUnrecoverableErrorStatus(B_BAD_DATA);
                     break;
                  }
               }
               else
               {
                  LogTime(MUSCLE_LOG_DEBUG, "MessageIOGateway %p:  GetBodySize() returned [%s]\n", this, bsRet());
                  SetUnrecoverableErrorStatus(bsRet);
                  break;
               }
            }
         }

         if (_recvBuffer._offset >= hs)  // if we got here, we're ready to read the body of the incoming Message
         {
            if ((_recvBuffer._offset < bb->GetNumBytes())&&(ReceiveMoreData(readBytes, maxBytes, bb->GetNumBytes()).IsError())) break;
            if (_recvBuffer._offset == bb->GetNumBytes())
            {
               // Finished receiving message bytes... now reconstruct that bad boy!
               MessageRef msg = UnflattenHeaderAndMessage(_recvBuffer._buffer);
               _recvBuffer.Reset();  // reset our state for the next one!
               ForgetScratchReceiveBufferIfSubclassIsStillUsingIt();

               if (msg() == NULL) {SetUnrecoverableErrorStatus(msg.GetStatus() | B_BAD_DATA); break;}
               CallMessageReceivedFromGateway(receiver, msg);
            }
         }
      }
   }

   return ((readBytes==0)&&(GetUnrecoverableErrorStatus().IsError())) ? io_status_t(GetUnrecoverableErrorStatus()) : io_status_t(readBytes);
}

// For this method, B_NO_ERROR means "We got all the data we had room for", and B_ERROR
// means "short read".  A real network error will also cause SetUnrecoverableErrorStatus() to be called.
status_t
MessageIOGateway :: ReceiveMoreData(uint32 & readBytes, uint32 & maxBytes, uint32 maxArraySize)
{
   TCHECKPOINT;

   const uint32 attemptSize       = muscleMin(maxBytes, (uint32)((maxArraySize>_recvBuffer._offset)?(maxArraySize-_recvBuffer._offset):0));
   const io_status_t numBytesRead = GetDataIO()() ? GetDataIO()()->Read(_recvBuffer._buffer()->GetBuffer()+_recvBuffer._offset, attemptSize) : io_status_t(B_BAD_OBJECT);
   if (numBytesRead.IsOK())
   {
      maxBytes            -= numBytesRead.GetByteCount();
      readBytes           += numBytesRead.GetByteCount();
      _recvBuffer._offset += numBytesRead.GetByteCount();
   }
   else SetUnrecoverableErrorStatus(numBytesRead.GetStatus());

   const int32 nbr = numBytesRead.GetByteCount();
   return ((nbr < 0)||((uint32)nbr < attemptSize)) ? B_ERROR : B_NO_ERROR;
}

#ifdef MUSCLE_ENABLE_ZLIB_ENCODING
ZLibCodec *
MessageIOGateway ::
GetCodec(int32 newEncoding, ZLibCodec * & setCodec) const
{
   TCHECKPOINT;

   if (muscleInRange(newEncoding, (int32)MUSCLE_MESSAGE_ENCODING_ZLIB_1, (int32)MUSCLE_MESSAGE_ENCODING_ZLIB_9))
   {
      const int newLevel = (newEncoding-MUSCLE_MESSAGE_ENCODING_ZLIB_1)+1;
      if ((setCodec == NULL)||(newLevel != setCodec->GetCompressionLevel()))
      {
         delete setCodec;  // oops, encoding change!  Throw out the old codec, if any
         setCodec = new ZLibCodec(newLevel);
      }
      return setCodec;
   }
   return NULL;
}
#endif

ByteBufferRef
MessageIOGateway ::
FlattenHeaderAndMessageAux(const MessageRef & msgRef) const
{
   TCHECKPOINT;

   ByteBufferRef ret;
   if (msgRef())
   {
      MessageReuseTagRef mrtRef;
      if (msgRef()->FindTag(PR_NAME_MESSAGE_REUSE_TAG, mrtRef).IsOK())
      {
         DECLARE_MUTEXGUARD(_messageReuseTagMutex);  // in case (msgRef) has been shared across threads!

         ByteBufferRef * bbRef = mrtRef()->GetByteBufferForEncoding(_outgoingEncoding);
         if (bbRef)
         {
            if (bbRef->GetItemPointer()) ret = *bbRef;  // re-use the cached bytes from a neighboring gateway!
            else
            {
               ret = FlattenHeaderAndMessage(msgRef);
               if (ret()) *bbRef = ret;
            }
         }
      }
   }
   return ret() ? std_move_if_available(ret) : FlattenHeaderAndMessage(msgRef);  // the standard approach (every gateway for himself)
}

ByteBufferRef
MessageIOGateway ::
FlattenHeaderAndMessage(const MessageRef & msgRef) const
{
   ByteBufferRef ret;
   if (msgRef())
   {
      const uint32 hs = GetHeaderSize();
      const uint32 msgFlatSize = msgRef()->FlattenedSize();
      ret = GetByteBufferFromPool(hs+msgFlatSize);
      if (ret())
      {
         msgRef()->FlattenToBytes(ret()->GetBuffer()+hs, msgFlatSize);

         int32 encoding = MUSCLE_MESSAGE_ENCODING_DEFAULT;

#ifdef MUSCLE_ENABLE_ZLIB_ENCODING
         if (ret()->GetNumBytes() >= 32)  // below 32 bytes, the compression headers usually offset the benefits
         {
            ZLibCodec * enc = GetCodec(_outgoingEncoding, _sendCodec);
            if (enc)
            {
               ByteBufferRef compressedRef = enc->Deflate(ret()->GetBuffer()+hs, ret()->GetNumBytes()-hs, AreOutgoingMessagesIndependent(), hs);
               if (compressedRef())
               {
                  encoding = MUSCLE_MESSAGE_ENCODING_ZLIB_1+enc->GetCompressionLevel()-1;
                  ret = std_move_if_available(compressedRef);
               }
               else ret = B_ZLIB_ERROR;  // uh oh, the compressor failed
            }
         }
#endif

         if (ret())
         {
            uint8 * lhb = ret()->GetBuffer();
            DefaultEndianConverter::Export(ret()->GetNumBytes()-hs, &lhb[0*sizeof(uint32)]);
            DefaultEndianConverter::Export(encoding,                &lhb[1*sizeof(uint32)]);
         }
      }
   }
   return ret;
}

MessageRef MessageIOGateway :: UnflattenHeaderAndMessage(const ConstByteBufferRef & bufRef) const
{
   if (bufRef() == NULL) return B_BAD_ARGUMENT;

   uint32 offset = GetHeaderSize();
   if (offset < (2*sizeof(uint32))) return B_LOGIC_ERROR;  // header size can't be less than what we're going to read out of it, below

   const uint32 bufSize = bufRef()->GetNumBytes();
   if (bufSize < offset) return B_BAD_ARGUMENT; // buffer size can't be less than the header size

   TCHECKPOINT;

   MessageRef ret = GetMessageFromPool();
   MRETURN_ON_ERROR(ret);

   const uint8 * lhb    = bufRef()->GetBuffer();
   const uint32 lhbSize = DefaultEndianConverter::Import<uint32>(&lhb[0*sizeof(uint32)]);
   if ((offset+lhbSize) != bufSize)
   {
      LogTime(MUSCLE_LOG_DEBUG, "MessageIOGateway %p:  Unexpected lhb size " UINT32_FORMAT_SPEC ", expected " UINT32_FORMAT_SPEC "\n", this, lhbSize, bufSize-offset);
      return B_BAD_DATA;
   }

   const int32 encoding = DefaultEndianConverter::Import<int32>(&lhb[1*sizeof(uint32)]);

   const ByteBuffer * bb = bufRef();  // default; may be changed below

#ifdef MUSCLE_ENABLE_ZLIB_ENCODING
   ByteBufferRef expRef;  // must be declared outside the brackets below!
   ZLibCodec * enc = GetCodec(encoding, _recvCodec);
   if (enc)
   {
      expRef = enc->Inflate(bb->GetBuffer()+offset, bufSize-offset, _maxIncomingMessageSize);
      if (expRef())
      {
         bb = expRef();
         offset = 0;
      }
      else
      {
         LogTime(MUSCLE_LOG_DEBUG, "MessageIOGateway %p:  Error inflating compressed byte buffer! [%s]\n", this, expRef.GetStatus()());
         return expRef.GetStatus();
      }
   }
#else
   if (encoding != MUSCLE_MESSAGE_ENCODING_DEFAULT) return B_UNIMPLEMENTED;
#endif

   DataUnflattener unflat(*bb, MUSCLE_NO_LIMIT, offset);
   MRETURN_ON_ERROR(ret()->Unflatten(unflat));
   return ret;
}

// Returns the size of the pre-flattened-message header section, in bytes.
// The default format has an 8-byte header (4 bytes for message length, 4 bytes for encoding-type)
uint32
MessageIOGateway ::
GetHeaderSize() const
{
   return 2 * sizeof(uint32);  // one long for the body length, and one long encoding ID
}

status_t
MessageIOGateway ::
GetBodySize(const uint8 * headerBuf, uint32 & retNumBytes) const
{
   if (muscleInRange(DefaultEndianConverter::Import<uint32>(&headerBuf[1*sizeof(uint32)]), (uint32)MUSCLE_MESSAGE_ENCODING_DEFAULT, (uint32)MUSCLE_MESSAGE_ENCODING_END_MARKER-1))
   {
      retNumBytes = DefaultEndianConverter::Import<uint32>(&headerBuf[0*sizeof(uint32)]);
      return B_NO_ERROR;
   }
   else return B_BAD_DATA;
}

bool
MessageIOGateway ::
HasBytesToOutput() const
{
   return ((GetUnrecoverableErrorStatus().IsOK())&&((_sendBuffer._buffer())||(GetOutgoingMessageQueue().HasItems())));
}

void
MessageIOGateway ::
Reset()
{
   TCHECKPOINT;

   AbstractMessageIOGateway::Reset();

#ifdef MUSCLE_ENABLE_ZLIB_ENCODING
   delete _sendCodec; _sendCodec = NULL;
   delete _recvCodec; _recvCodec = NULL;
#endif

   _sendBuffer.Reset();
   _recvBuffer.Reset();
}

MessageRef MessageIOGateway :: CreateSynchronousPingMessage(uint32 syncPingCounter) const
{
   MessageRef pingMsg = GetMessageFromPool(PR_COMMAND_PING);
   MRETURN_ON_ERROR(pingMsg);
   MRETURN_ON_ERROR(pingMsg()->AddInt32("_miosp", syncPingCounter));
   return pingMsg;
}

status_t MessageIOGateway :: ExecuteSynchronousMessaging(AbstractGatewayMessageReceiver * optReceiver, uint64 timeoutPeriod)
{
   const DataIO * dio = GetDataIO()();
   if ((dio == NULL)||(dio->GetReadSelectSocket().GetFileDescriptor() < 0)||(dio->GetWriteSelectSocket().GetFileDescriptor() < 0)) return B_BAD_OBJECT;

   MessageRef pingMsg = CreateSynchronousPingMessage(_syncPingCounter);
   if (pingMsg() == NULL) return B_ERROR("CreateSynchronousPingMessage() failed");

   MRETURN_ON_ERROR(AddOutgoingMessage(pingMsg));

   _pendingSyncPingCounter = _syncPingCounter;
   if (++_syncPingCounter == (uint32)-1) _syncPingCounter = 0;
   const status_t ret =  AbstractMessageIOGateway::ExecuteSynchronousMessaging(optReceiver, timeoutPeriod);
   _pendingSyncPingCounter = (uint32)-1;  // in case we were in _noRPCReply mode and so it never got cleared by any PR_RESULT_PONG handler
   return ret;
}

void MessageIOGateway :: SynchronousMessageReceivedFromGateway(const MessageRef & msg, void * userData, AbstractGatewayMessageReceiver & r)
{
   if ((_pendingSyncPingCounter != (uint32)-1)&&(IsSynchronousPongMessage(msg, _pendingSyncPingCounter)))
   {
      // Yay, we found our pong Message, so we are no longer waiting for one.
      _pendingSyncPingCounter = (uint32)-1;
   }
   else AbstractMessageIOGateway::SynchronousMessageReceivedFromGateway(msg, userData, r);
}

bool MessageIOGateway :: IsSynchronousPongMessage(const MessageRef & msg, uint32 pendingSyncPingCounter) const
{
   return ((msg())&&(msg()->what == PR_RESULT_PONG)&&((uint32) msg()->GetInt32("_miosp", -1) == pendingSyncPingCounter));
}

MessageRef MessageIOGateway :: ExecuteSynchronousMessageRPCCall(const Message & requestMessage, const IPAddressAndPort & targetIAP, uint64 timeoutPeriod)
{
   const uint64 timeBeforeConnect = GetRunTime64();

   ConstSocketRef s = Connect(targetIAP, NULL, NULL, true, timeoutPeriod);
   MRETURN_ON_ERROR(s);

   if (timeoutPeriod != MUSCLE_TIME_NEVER)
   {
      const uint64 connectDuration = GetRunTime64()-timeBeforeConnect;
      timeoutPeriod = (timeoutPeriod > connectDuration) ? (timeoutPeriod-connectDuration) : 0;
   }

   DataIORef oldIO = GetDataIO();
   TCPSocketDataIO tsdio(s, false);
   SetDataIO(DummyDataIORef(tsdio));
   QueueGatewayMessageReceiver receiver;

   MessageRef retMsg;
   {
      DummyMessageRef reqRef(const_cast<Message &>(requestMessage));

      status_t ret;
      if ((AddOutgoingMessage(reqRef).IsOK(ret))&&(ExecuteSynchronousMessaging(&receiver, timeoutPeriod).IsOK(ret)))
      {
         retMsg = receiver.GetMessages().HasItems() ? receiver.GetMessages().Head() : GetMessageFromPool();
      }
      else retMsg.SetStatus(ret);

      Reset(); // avoid a potential dangling-reference in the outgoing Message queue after a failure
   }

   SetDataIO(oldIO);  // restore any previous I/O

   return retMsg;
}

status_t MessageIOGateway :: ExecuteSynchronousMessageSend(const Message & requestMessage, const IPAddressAndPort & targetIAP, uint64 timeoutPeriod)
{
   status_t ret = B_ERROR;
   const uint64 timeBeforeConnect = GetRunTime64();
   ConstSocketRef s = Connect(targetIAP, NULL, NULL, true, timeoutPeriod);
   if (s())
   {
      if (timeoutPeriod != MUSCLE_TIME_NEVER)
      {
         const uint64 connectDuration = GetRunTime64()-timeBeforeConnect;
         timeoutPeriod = (timeoutPeriod > connectDuration) ? (timeoutPeriod-connectDuration) : 0;
      }

      DataIORef oldIO = GetDataIO();
      TCPSocketDataIO tsdio(s, false);
      SetDataIO(DummyDataIORef(tsdio));
      QueueGatewayMessageReceiver receiver;
      DummyMessageRef reqRef(const_cast<Message &>(requestMessage));
      if (AddOutgoingMessage(reqRef).IsOK(ret))
      {
         NestCountGuard ncg(_noRPCReply);  // so that we'll return as soon as we've sent the request Message, and not wait for a reply Message.
         ret = ExecuteSynchronousMessaging(&receiver, timeoutPeriod);
         Reset(); // avoid a potential dangling-reference in the outgoing Message queue after a failure
      }
      SetDataIO(oldIO);
   }
   return ret;
}

CountedMessageIOGateway :: CountedMessageIOGateway(int32 outgoingEncoding)
   : MessageIOGateway(outgoingEncoding)
   , _outgoingByteCount(0)
{
   // empty
}

status_t CountedMessageIOGateway :: AddOutgoingMessage(const MessageRef & messageRef)
{
   MRETURN_ON_ERROR(MessageIOGateway::AddOutgoingMessage(messageRef));

   const uint32 msgSize = messageRef()?messageRef()->FlattenedSize():0;
   if (GetOutgoingMessageQueue().GetNumItems() > 1) _outgoingByteCount += msgSize;
                                               else _outgoingByteCount  = msgSize;  // semi-paranoia about meddling via GetOutgoingMessageQueue() access
   return B_NO_ERROR;
}

void CountedMessageIOGateway :: Reset()
{
   MessageIOGateway::Reset();
   _outgoingByteCount = 0;
}

status_t CountedMessageIOGateway :: PopNextOutgoingMessage(MessageRef & outMsg)
{
   MRETURN_ON_ERROR(MessageIOGateway::PopNextOutgoingMessage(outMsg));

   if (GetOutgoingMessageQueue().HasItems())
   {
      const uint32 retSize = outMsg()?outMsg()->FlattenedSize():0;
      _outgoingByteCount = (retSize<_outgoingByteCount) ? (_outgoingByteCount-retSize) : 0;  // paranoia to avoid underflow
   }
   else _outgoingByteCount = 0;  // semi-paranoia about meddling via GetOutgoingMessageQueue() access

   return B_NO_ERROR;
}

} // end namespace muscle
