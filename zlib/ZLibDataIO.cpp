/* This file is Copyright 2000-2026 Meyer Sound Laboratories Inc.  See the included LICENSE.txt file for details. */

#ifdef MUSCLE_ENABLE_ZLIB_ENCODING

#include "zlib/ZLibDataIO.h"
#include "system/GlobalMemoryAllocator.h"
#include "zlib.h"  // deliberately pathless, to avoid mixing captive headers with system libz

namespace muscle {

#ifdef MUSCLE_ENABLE_MEMORY_TRACKING
static void * muscleZLibAlloc(void *, uInt items, uInt size) {return muscleAlloc(((size_t)items)*size);}
static void muscleZLibFree(void *, void * address) {muscleFree(address);}
# define MUSCLE_ZLIB_ALLOC muscleZLibAlloc
# define MUSCLE_ZLIB_FREE  muscleZLibFree
#else
# define MUSCLE_ZLIB_ALLOC Z_NULL
# define MUSCLE_ZLIB_FREE  Z_NULL
#endif

class ZLibDataIOImp : public DataIO
{
public:
   ZLibDataIOImp(const DataIORef & childIO, int compressionLevel, bool useGZip)
      : _compressionLevel(compressionLevel)
      , _useGZip(useGZip)
   {
      Init();
      (void) SetChildDataIO(childIO);  // necessary to get the ZLib stuff initialized
   }

   ~ZLibDataIOImp() {CleanupZLib();}

   status_t SetChildDataIO(const DataIORef & dio)
   {
      CleanupZLib();
      Init();

      _childDataIO     = dio;
      _inputStreamOkay = (GetChildDataIO()() != NULL);

      if (_useGZip)
      {
         // Code to enable GZ-compression mode borrowed from:  https://stackoverflow.com/a/2121190/131930
         const int enableGZWindowBits = MAX_WBITS+16; /* MAX_WBITS is default, plus 16 to enable gzip format */
         _inflateAllocated = _inflateOkay = ((_inputStreamOkay)&&(inflateInit2(&_readInflater, enableGZWindowBits)                                   == Z_OK));
         _deflateAllocated =                (deflateInit2(&_writeDeflater, _compressionLevel, Z_DEFLATED, enableGZWindowBits, 8, Z_DEFAULT_STRATEGY) == Z_OK);
      }
      else
      {
         _inflateAllocated = _inflateOkay = ((_inputStreamOkay)&&(inflateInit(&_readInflater) == Z_OK));
         _deflateAllocated =                 (deflateInit(&_writeDeflater, _compressionLevel) == Z_OK);
      }

      return ((_inflateAllocated)&&(_deflateAllocated)) ? B_NO_ERROR : B_ERROR("zlib init failure");
   }

#define ZLIB_READ_COPY_TO_USER                                                            \
   if (_readInflater.next_out > _sendToUser)                                              \
   {                                                                                      \
      const uint32 bytesToCopy = muscleMin(size, (uint32)(_readInflater.next_out-_sendToUser)); \
      memcpy(buffer, _sendToUser, bytesToCopy);                                           \
      uint8 * buf8 = (uint8 *) buffer;                                                    \
      buffer       = buf8+bytesToCopy;                                                    \
      bytesAdded  += bytesToCopy;                                                         \
      size        -= bytesToCopy;                                                         \
      _sendToUser += bytesToCopy;                                                         \
      if (_sendToUser == _readInflater.next_out)                                          \
      {                                                                                   \
         _sendToUser = _readInflater.next_out = _inflatedBuf;                             \
         _readInflater.avail_out = sizeof(_inflatedBuf);                                  \
      }                                                                                   \
   }

#define ZLIB_READ_INFLATE                                              \
   if (_inflateOkay)                                                   \
   {                                                                   \
      const int zRet = inflate(&_readInflater, Z_NO_FLUSH);            \
      if ((zRet != Z_OK)&&(zRet != Z_BUF_ERROR)) _inflateOkay = false; \
      ZLIB_READ_COPY_TO_USER;                                          \
   }

   virtual io_status_t Read(void * buffer, uint32 size)
   {
      io_status_t bytesAdded;

      DataIO * childIO = GetChildDataIO()();
      if (childIO)
      {
         ZLIB_READ_COPY_TO_USER; // First, hand any pre-inflated bytes over to the user
         ZLIB_READ_INFLATE;      // Then try to inflate some more bytes

         // Lastly, try to read and inflate some more bytes from our stream
         if (_inputStreamOkay)
         {
            if (_readInflater.avail_in == 0) _readInflater.next_in = _toInflateBuf;
            uint8 * readInto = _readInflater.next_in + _readInflater.avail_in;
            const int32 bytesRead = childIO->Read(readInto, (int32) ((_toInflateBuf+sizeof(_toInflateBuf))-readInto)).GetByteCount();
            if (bytesRead >= 0)
            {
               _readInflater.avail_in += bytesRead;
               ZLIB_READ_INFLATE;
            }
            else _inputStreamOkay = false;
         }
      }
      return (bytesAdded.GetByteCount() > 0) ? bytesAdded : (((_inputStreamOkay)&&(_inflateOkay)) ? io_status_t() : io_status_t(_inputStreamOkay ? B_ZLIB_ERROR : B_IO_ERROR));
   }

   virtual io_status_t Write(const void * buffer, uint32 size)
   {
      return WriteAux(buffer, size, false, NULL);
   }

   io_status_t WriteDeflatedOutputToChild()
   {
      DataIO * childIO = GetChildDataIO()();
      if (childIO == NULL) return B_BAD_OBJECT;

      io_status_t totalBytesWritten;
      while(_writeDeflater.next_out > _sendToChild)
      {
         const io_status_t bytesWritten = childIO->Write(_sendToChild, (uint32)(_writeDeflater.next_out-_sendToChild));
         MTALLY_BYTES_OR_RETURN_ON_ERROR_OR_BREAK(totalBytesWritten, bytesWritten);

         _sendToChild += bytesWritten.GetByteCount();
         if (_sendToChild == _writeDeflater.next_out)
         {
            _sendToChild = _writeDeflater.next_out = _deflatedBuf;
            _writeDeflater.avail_out = sizeof(_deflatedBuf);
         }
      }
      return totalBytesWritten;
   }

   MUSCLE_NODISCARD virtual uint64 GetOutputStallLimit() const
   {
      const DataIO * childIO = GetChildDataIO()();
      return childIO ? childIO->GetOutputStallLimit() : DataIO::GetOutputStallLimit();
   }

   virtual void FlushOutput()
   {
      DataIO * childIO = GetChildDataIO()();
      if (childIO)
      {
         for (uint32 i=0; i<3; i++) (void) WriteAux(NULL, 0, true, NULL);  // try to flush any/all buffered data out first...
         childIO->FlushOutput();
      }
   }

   virtual void Shutdown()
   {
      FlushOutput();

      DataIO * childIO = GetChildDataIO()();
      if (childIO) childIO->Shutdown();

      CleanupZLib();
      _inputStreamOkay = false;
   }

   virtual const ConstSocketRef & GetReadSelectSocket() const
   {
      DataIO * childIO = GetChildDataIO()();
      return childIO ? childIO->GetReadSelectSocket()  : GetDefaultObjectForType<ConstSocketRef>();
   }

   virtual const ConstSocketRef & GetWriteSelectSocket() const
   {
      DataIO * childIO = GetChildDataIO()();
      return childIO ? childIO->GetWriteSelectSocket() : GetDefaultObjectForType<ConstSocketRef>();
   }

   virtual bool WantsOnReadReadyCallback() const
   {
      DataIO * childIO = GetChildDataIO()();
      return ((childIO)&&(childIO->WantsOnReadReadyCallback()));
   }

   virtual void OnReadReady()
   {
      DataIO * childIO = GetChildDataIO()();
      if (childIO) childIO->OnReadReady();
   }

   virtual bool WantsOnWriteReadyCallback() const
   {
      DataIO * childIO = GetChildDataIO()();
      return ((childIO)&&((childIO->WantsOnWriteReadyCallback())||((HasBufferedOutput())&&(childIO->CanWrite()))));
   }

   virtual void OnWriteReady()
   {
      DataIO * childIO = GetChildDataIO()();
      if (childIO) childIO->OnWriteReady();

      (void) WriteAux(NULL, 0, false, NULL);
   }

   virtual bool CanRead() const
   {
      DataIO * childIO = GetChildDataIO()();
      return ((childIO)&&(childIO->CanRead()));
   }

   virtual bool CanWrite() const
   {
      DataIO * childIO = GetChildDataIO()();
      return ((childIO)&&(childIO->CanWrite()));
   }

   const DataIORef & GetChildDataIO() const {return _childDataIO;}

private:
   DataIORef _childDataIO;

   int _compressionLevel;

   uint8 _toInflateBuf[2048];
   uint8 _inflatedBuf[2048];
   const uint8 * _sendToUser;
   bool _inflateAllocated;
   bool _inflateOkay;
   bool _inputStreamOkay;
   z_stream _readInflater;

   uint8 _toDeflateBuf[2048];
   uint8 _deflatedBuf[2048];
   const uint8 * _sendToChild;
   bool _deflateAllocated;
   z_stream _writeDeflater;

   const bool _useGZip;
   DECLARE_COUNTED_OBJECT(ZLibDataIO);

   // Note:  assumes nothing is allocated!
   void Init()
   {
      InitStream(_readInflater, _toInflateBuf, _inflatedBuf, sizeof(_inflatedBuf));
      _inflateAllocated = _inflateOkay = _inputStreamOkay = false;
      _sendToUser = _inflatedBuf;

      InitStream(_writeDeflater, _toDeflateBuf, _deflatedBuf, sizeof(_deflatedBuf));
      _deflateAllocated = false;
      _sendToChild = _deflatedBuf;
   }

   void CleanupZLib()
   {
      if (_inflateAllocated)
      {
         inflateEnd(&_readInflater);
         _inflateAllocated = _inflateOkay = false;
      }
      if (_deflateAllocated)
      {
         bool isFinished = false;
         while((isFinished == false)&&(WriteAux(NULL, 0, true, &isFinished).IsOK())) {/* empty */}
         deflateEnd(&_writeDeflater);
         _deflateAllocated = false;
      }
   }

   void InitStream(z_stream & stream, uint8 * toStreamBuf, uint8 * fromStreamBuf, uint32 bufSize)
   {
      stream.next_in   = toStreamBuf;
      stream.avail_in  = 0;
      stream.total_in  = 0;

      stream.next_out  = fromStreamBuf;
      stream.avail_out = bufSize;
      stream.total_out = 0;

      stream.zalloc    = MUSCLE_ZLIB_ALLOC;
      stream.zfree     = MUSCLE_ZLIB_FREE;
      stream.opaque    = Z_NULL;
   }

   MUSCLE_NODISCARD bool HasBufferedOutput() const {return ((_sendToChild < _writeDeflater.next_out)||(_writeDeflater.avail_in > 0));}

   io_status_t WriteAux(const void * buffer, uint32 size, bool flushAtEnd, bool * optFinishingUp)
   {
      if ((GetChildDataIO()())&&(_deflateAllocated))
      {
         const io_status_t preWrittenToChildBytes = WriteDeflatedOutputToChild();
         MRETURN_ON_ERROR(preWrittenToChildBytes);

         int32 bytesAbsorbed = 0;

         if (_writeDeflater.avail_in == 0) _writeDeflater.next_in = _toDeflateBuf;
         if (buffer)
         {
            uint8 * writeTo = _writeDeflater.next_in + _writeDeflater.avail_in;
            const uint32 bytesToCopy = muscleMin((uint32)((_toDeflateBuf+sizeof(_toDeflateBuf))-writeTo), size);
            memcpy(writeTo, buffer, bytesToCopy);
            _writeDeflater.avail_in += bytesToCopy;
            bytesAbsorbed           += bytesToCopy;
         }

         const int zRet = deflate(&_writeDeflater, optFinishingUp ? Z_FINISH : (((flushAtEnd)&&(buffer==NULL)) ? Z_SYNC_FLUSH : Z_NO_FLUSH));

              if ((optFinishingUp)&&(zRet == Z_STREAM_END)) *optFinishingUp = true;
         else if ((zRet != Z_OK)&&(zRet != Z_BUF_ERROR))    return B_ZLIB_ERROR;

         const io_status_t postWrittenToChildBytes = WriteDeflatedOutputToChild();
         MRETURN_ON_ERROR(postWrittenToChildBytes);

         // Try to avoid returning 0 just because zlib needed buffers to be flushed; blocking callers don't like it when WriteFully() returns a short write
         // Note that at this point we know that (zRet) is either Z_OK or Z_STREAM_END (nonfatal) or Z_BUF_ERROR (nonfatal), because otherwise we would have returned B_ZLIB_ERROR already.
         return bytesAbsorbed ? io_status_t(bytesAbsorbed) : (((zRet != Z_OK)&&(preWrittenToChildBytes.GetByteCount()==0)&&(postWrittenToChildBytes.GetByteCount()==0)) ? io_status_t() : WriteAux(buffer, size, flushAtEnd, optFinishingUp));
      }
      return B_BAD_OBJECT;
   }
};

ZLibDataIO :: ZLibDataIO(int compressionLevel)
   : _imp(new ZLibDataIOImp(DataIORef(), compressionLevel, false))
{
   // empty
}

ZLibDataIO :: ZLibDataIO(const DataIORef & childIO, int compressionLevel)
   : _imp(new ZLibDataIOImp(childIO, compressionLevel, false))
{
   // empty
}

ZLibDataIO :: ZLibDataIO(const DataIORef & childIO, int compressionLevel, bool useGZFormat)
   : _imp(new ZLibDataIOImp(childIO, compressionLevel, useGZFormat))
{
   // empty
}

ZLibDataIO :: ~ZLibDataIO()
{
   delete _imp;
}

io_status_t ZLibDataIO :: Read(void * buffer, uint32 size)
{
   return _imp ? _imp->Read(buffer, size) : io_status_t(B_BAD_OBJECT);
}

io_status_t ZLibDataIO :: Write(const void * buffer, uint32 size)
{
   return _imp ? _imp->Write(buffer, size) : io_status_t(B_BAD_OBJECT);
}

uint64 ZLibDataIO :: GetOutputStallLimit() const
{
   return _imp ? _imp->GetOutputStallLimit() : DataIO::GetOutputStallLimit();
}

void ZLibDataIO :: FlushOutput()
{
   if (_imp) _imp->FlushOutput();
}

void ZLibDataIO :: Shutdown()
{
   if (_imp) _imp->Shutdown();
}

const ConstSocketRef & ZLibDataIO :: GetReadSelectSocket() const
{
   return _imp ? _imp->GetReadSelectSocket() : GetDefaultObjectForType<ConstSocketRef>();
}

const ConstSocketRef & ZLibDataIO :: GetWriteSelectSocket() const
{
   return _imp ? _imp->GetWriteSelectSocket() : GetDefaultObjectForType<ConstSocketRef>();
}

bool ZLibDataIO :: WantsOnReadReadyCallback() const
{
   return _imp ? _imp->WantsOnReadReadyCallback() : false;
}

void ZLibDataIO :: OnReadReady()
{
   if (_imp) _imp->OnReadReady();
}

bool ZLibDataIO :: WantsOnWriteReadyCallback() const
{
   return _imp ? _imp->WantsOnWriteReadyCallback() : false;
}

void ZLibDataIO :: OnWriteReady()
{
   if (_imp) _imp->OnWriteReady();
}

bool ZLibDataIO :: CanRead() const
{
   return _imp ? _imp->CanRead() : false;
}

bool ZLibDataIO :: CanWrite() const
{
   return _imp ? _imp->CanWrite() : false;
}

status_t ZLibDataIO :: SetChildDataIO(const DataIORef & childDataIO)
{
   return _imp ? _imp->SetChildDataIO(childDataIO) : B_BAD_OBJECT;
}

const DataIORef & ZLibDataIO :: GetChildDataIO() const
{
   return _imp ? _imp->GetChildDataIO() : GetDefaultObjectForType<DataIORef>();
}

} // end namespace muscle

#endif
