/* This file is Copyright 2000-2026 Meyer Sound Laboratories Inc.  See the included LICENSE.txt file for details. */

#include "dataio/AsyncDataIO.h"
#include "util/NetworkUtilityFunctions.h"
#include "util/SocketMultiplexer.h"

namespace muscle {

AsyncDataIO :: ~AsyncDataIO()
{
   AsyncDataIO::ShutdownInternalThread();  // note that if we are subclassed, the subclass dtor should also call ShutdownInternalThread(), to avoid a race condition of internal-thread-vs-destructors
}

io_status_t AsyncDataIO :: Read(void * buffer, uint32 size)
{
   if (IsInternalThreadRunning() == false) {LogTime(MUSCLE_LOG_ERROR, "StartInternalThread() must be called before calling AsyncDataIO::Read()!\n"); return B_BAD_OBJECT;}
   return ReceiveData(GetOwnerWakeupSocket(), buffer, size, false);
}

io_status_t AsyncDataIO :: Write(const void * buffer, uint32 size)
{
   if (IsInternalThreadRunning() == false) {LogTime(MUSCLE_LOG_ERROR, "StartInternalThread() must be called before calling AsyncDataIO::Write()!\n"); return B_BAD_OBJECT;}
   const io_status_t ret = SendData(GetOwnerWakeupSocket(), buffer, size, false);
   if (ret.IsOK()) _mainThreadBytesWritten += ret.GetByteCount();  // we count the bytes written, so that Seek()/Flush()/Shutdown() commands can be re-spliced into the stream later if necessary
   return ret;
}

status_t AsyncDataIO :: Seek(int64 offset, int whence)
{
   if (IsInternalThreadRunning() == false) {LogTime(MUSCLE_LOG_ERROR, "StartInternalThread() must be called before calling AsyncDataIO::Seek()!\n"); return B_BAD_OBJECT;}

   DECLARE_NAMED_MUTEXGUARD(mg, _asyncCommandsMutex);

   const status_t ret = _asyncCommands.AddTail(AsyncCommand(_mainThreadBytesWritten, ASYNC_COMMAND_SEEK, offset, whence));
   mg.UnlockEarly();
   if (ret.IsOK()) NotifyInternalThread();

   return ret;
}

status_t AsyncDataIO :: Truncate()
{
   if (IsInternalThreadRunning() == false) {LogTime(MUSCLE_LOG_ERROR, "StartInternalThread() must be called before calling AsyncDataIO::Truncate()!\n"); return B_BAD_OBJECT;}

   DECLARE_NAMED_MUTEXGUARD(mg, _asyncCommandsMutex);

   const status_t ret = _asyncCommands.AddTail(AsyncCommand(_mainThreadBytesWritten, ASYNC_COMMAND_TRUNCATE));
   mg.UnlockEarly();
   if (ret.IsOK()) NotifyInternalThread();

   return ret;
}

void AsyncDataIO :: FlushOutput()
{
   if (IsInternalThreadRunning())
   {
      DECLARE_NAMED_MUTEXGUARD(mg, _asyncCommandsMutex);
      const status_t ret = _asyncCommands.AddTail(AsyncCommand(_mainThreadBytesWritten, ASYNC_COMMAND_FLUSH));
      mg.UnlockEarly();
      if (ret.IsOK()) NotifyInternalThread();
   }
   else LogTime(MUSCLE_LOG_ERROR, "StartInternalThread() must be called before calling AsyncDataIO::FlushOutput()!\n");
}

void AsyncDataIO :: Shutdown()
{
   if (IsInternalThreadRunning())
   {
      DECLARE_NAMED_MUTEXGUARD(mg, _asyncCommandsMutex);
      const status_t ret = _asyncCommands.AddTail(AsyncCommand(_mainThreadBytesWritten, ASYNC_COMMAND_SHUTDOWN));
      mg.UnlockEarly();
      if (ret.IsOK()) NotifyInternalThread();
   }
   else ProxyDataIO::Shutdown();
}

void AsyncDataIO :: ShutdownInternalThread(bool waitForThread)
{
   _mainThreadNotifySocket.Reset();  // so that the internal thread will know to exit now
   Thread::ShutdownInternalThread(waitForThread);
}

status_t AsyncDataIO :: StartInternalThread()
{
   if (IsInternalThreadRunning()) return B_ALREADY_RUNNING;

   MRETURN_ON_ERROR(CreateConnectedSocketPair(_mainThreadNotifySocket, _ioThreadNotifySocket));
   return Thread::StartInternalThread();
}

void AsyncDataIO :: NotifyInternalThread()
{
   const char buf = 'j';
   (void) SendData(_mainThreadNotifySocket, &buf, sizeof(buf), false);
}

void AsyncDataIO :: InternalThreadEntry()
{
   bool exitWhenDoneWriting = false;
   bool keepGoing = true;
   uint64 ioThreadBytesWritten = 0;
   AsyncCommand curCmd;

   char fromMainThreadBuf[4096];
   uint32 fromMainThreadBufReadIdx  = 0;  // which byte to read out of (fromMainThreadBuf) next
   uint32 fromMainThreadBufNumValid = 0;  // how many bytes are currently in (fromMainThreadBuf) (including already-read ones)

   char fromChildIOBuf[4096];
   uint32 fromChildIOBufReadIdx  = 0;  // which byte to read out of (fromChildIOBuf) next
   uint32 fromChildIOBufNumValid = 0;  // how many bytes are currently in (fromChildIOBuf) (including already-read ones)

   // Copy these out to member variables so that WriteToMainThread() can access them
   _fromChildIOBuf         = fromChildIOBuf;
   _fromChildIOBufSize     = sizeof(fromChildIOBuf);
   _fromChildIOBufReadIdx  = &fromChildIOBufReadIdx;
   _fromChildIOBufNumValid = &fromChildIOBufNumValid;

   uint64 pulseTime = MUSCLE_TIME_NEVER;
   SocketMultiplexer multiplexer;
   DataIORef childIORef = GetChildDataIO(); // keep a ref just to make sure it won't get deallocated out from under our feet
   DataIO  * childIO    = childIORef();     // just for convenience
   while(keepGoing)
   {
      const int childReadFD  = childIO?childIO->GetReadSelectSocket().GetFileDescriptor():-1;
      const int childWriteFD = childIO?childIO->GetWriteSelectSocket().GetFileDescriptor():-1;
      const int fromMainFD   = GetInternalThreadWakeupSocket().GetFileDescriptor();
      const int notifyFD     = _ioThreadNotifySocket.GetFileDescriptor();

      if ((childReadFD  >= 0)&&(((fromChildIOBufNumValid < sizeof(fromChildIOBuf))&&(childIO->CanRead()))||(childIO->WantsOnReadReadyCallback())))        (void) multiplexer.RegisterSocketForReadReady(childReadFD);
      if ((childWriteFD >= 0)&&(((fromMainThreadBufNumValid > fromMainThreadBufReadIdx)&&(childIO->CanWrite()))||(childIO->WantsOnWriteReadyCallback()))) (void) multiplexer.RegisterSocketForWriteReady(childWriteFD);

      if (fromMainFD >= 0)
      {
         if (fromMainThreadBufNumValid < sizeof(fromMainThreadBuf)) (void) multiplexer.RegisterSocketForReadReady(fromMainFD);
         if (fromChildIOBufNumValid > fromChildIOBufReadIdx)        (void) multiplexer.RegisterSocketForWriteReady(fromMainFD);
      }
      if (notifyFD >= 0) (void) multiplexer.RegisterSocketForReadReady(notifyFD);  // always be on the lookout for notifications...

      pulseTime = InternalThreadGetPulseTime(pulseTime);
      if (multiplexer.WaitForEvents(pulseTime).IsError()) break; // we block here, waiting for data availability or for the next pulse time
      if (pulseTime != MUSCLE_TIME_NEVER)
      {
         const uint64 now = GetRunTime64();
         if (now >= pulseTime) InternalThreadPulse(pulseTime);
      }

      // All the notify socket needs to do is make WaitForEvents() return.  We just read the junk notify-bytes and ignore them.
      if ((notifyFD >= 0)&&(multiplexer.IsSocketReadyForRead(notifyFD)))
      {
         char junk[128];
         if (ReceiveData(_ioThreadNotifySocket, junk, sizeof(junk), false).IsError()) break;
      }

      // Determine how many bytes until the next command in the output stream (we want them to be executed at the same point
      // in the I/O thread's output stream as they were called at in the main thread's output stream)
      uint32 numAsyncCommandsPending = 0;
      uint64 bytesUntilNextCommand = (uint64)-1;
      {
         DECLARE_MUTEXGUARD(_asyncCommandsMutex);
         if (_asyncCommands.HasItems())
         {
            const AsyncCommand & nextCmd = _asyncCommands.Head();
            if (nextCmd.GetStreamLocation() <= ioThreadBytesWritten)
            {
               bytesUntilNextCommand = 0;
               (void) _asyncCommands.RemoveHead(curCmd);
            }
            else bytesUntilNextCommand = (uint64) (nextCmd.GetStreamLocation()-ioThreadBytesWritten);
         }
         else if ((exitWhenDoneWriting)&&(fromMainThreadBufReadIdx == fromMainThreadBufNumValid)) keepGoing = false;

         numAsyncCommandsPending = _asyncCommands.GetNumItems();
      }

      if (bytesUntilNextCommand > 0)
      {
         // Read the data from the child FD, into our from-child buffer
         if ((childReadFD >= 0)&&(multiplexer.IsSocketReadyForRead(childReadFD)))
         {
            childIO->OnReadReady();

            if (fromChildIOBufNumValid < sizeof(fromChildIOBuf))
            {
               const int32 bytesRead = ProxyDataIO::Read(&fromChildIOBuf[fromChildIOBufNumValid], sizeof(fromChildIOBuf)-fromChildIOBufNumValid).GetByteCount();
               if (bytesRead >= 0) fromChildIOBufNumValid += bytesRead;
                              else break;
            }
         }

         if (childWriteFD >= 0)
         {
            if (multiplexer.IsSocketReadyForWrite(childWriteFD))
            {
               childIO->OnWriteReady();

               // Write the data from our from-main-thread buffer, to our child I/O
               const uint32 bytesToWriteToChild = (uint32) muscleMin(bytesUntilNextCommand, (uint64) (fromMainThreadBufNumValid-fromMainThreadBufReadIdx));
               if (bytesToWriteToChild > 0)
               {
                  const int32 bytesWritten = ProxyDataIO::Write(&fromMainThreadBuf[fromMainThreadBufReadIdx], bytesToWriteToChild).GetByteCount();
                  if (bytesWritten >= 0)
                  {
                     ioThreadBytesWritten         += bytesWritten;
                     fromMainThreadBufReadIdx     += bytesWritten;
                     if (fromMainThreadBufReadIdx == fromMainThreadBufNumValid) fromMainThreadBufReadIdx = fromMainThreadBufNumValid = 0;
                  }
                  else break;
               }
            }
            if ((fromMainThreadBufNumValid == fromMainThreadBufReadIdx)&&(numAsyncCommandsPending == 0)&&(exitWhenDoneWriting)) break;
         }

         if (fromMainFD >= 0)
         {
            // Read the data from the main thread's socket, into our from-main-thread buffer
            if ((fromMainThreadBufNumValid < sizeof(fromMainThreadBuf))&&(multiplexer.IsSocketReadyForRead(fromMainFD)))
            {
               const int32 bytesRead = ReceiveData(GetInternalThreadWakeupSocket(), &fromMainThreadBuf[fromMainThreadBufNumValid], sizeof(fromMainThreadBuf)-fromMainThreadBufNumValid, false).GetByteCount();
               if (bytesRead >= 0) fromMainThreadBufNumValid += bytesRead;
                              else exitWhenDoneWriting = true;
            }

            // Write the data from our from-child-IO buffer, to the main thread's socket
            if ((fromChildIOBufReadIdx < fromChildIOBufNumValid)&&(multiplexer.IsSocketReadyForWrite(fromMainFD)))
            {
               const uint32 bytesToWriteToMainThread = fromChildIOBufNumValid-fromChildIOBufReadIdx;
               const int32 bytesWritten = SendData(GetInternalThreadWakeupSocket(), &fromChildIOBuf[fromChildIOBufReadIdx], bytesToWriteToMainThread, false).GetByteCount();
               if (bytesWritten >= 0)
               {
                  fromChildIOBufReadIdx += bytesWritten;

                       if (fromChildIOBufReadIdx == fromChildIOBufNumValid) fromChildIOBufReadIdx = fromChildIOBufNumValid = 0;
                  else if (fromChildIOBufReadIdx > sizeof(fromChildIOBuf)/2)
                  {
                     const uint32 bytesRemaining = bytesToWriteToMainThread-bytesWritten;
                     if (bytesRemaining > 0)
                     {
                        // Move any still-to-be-send-to-main-thread bytes to the start of the buffer, to avoid running out of room at the end
                        memcpy(fromChildIOBuf, &fromChildIOBuf[fromChildIOBufReadIdx], bytesRemaining);
                        fromChildIOBufReadIdx  = 0;
                        fromChildIOBufNumValid = bytesRemaining;
                     }
                  }
               }
               else break;
            }
         }
      }
      else
      {
         switch(curCmd.GetCommand())
         {
            case ASYNC_COMMAND_SEEK:
               if (childIO) (void) ProxyDataIO::Seek(curCmd.GetOffset(), curCmd.GetWhence());
            break;

            case ASYNC_COMMAND_TRUNCATE:
               if (childIO) (void) ProxyDataIO::Truncate();
            break;

            case ASYNC_COMMAND_FLUSH:
               if (childIO) childIO->FlushOutput();
            break;

            case ASYNC_COMMAND_SHUTDOWN:
               if (childIO)
               {
                  childIO->Shutdown();
                  childIO = NULL;
               }
               keepGoing = false;
            break;

            default:
               LogTime(MUSCLE_LOG_ERROR, "AsyncDataIO:  Unknown ASYNC_COMMAND code %u\n", curCmd.GetCommand());
            break;
         }
      }
   }

   ResetFromChildState();  // just to be tidy
}

// Should only be called from inside InternalThreadEntry() (e.g. by InternalThreadPulse())
uint32 AsyncDataIO :: WriteToMainThread(const uint8 * bytes, uint32 numBytes, bool allowPartial)
{
   const uint32 freeSpaceAvailable = _fromChildIOBufSize-(*_fromChildIOBufNumValid);
   if ((allowPartial == false)&&(freeSpaceAvailable < numBytes)) return 0;

   const uint32 numToWrite = muscleMin(numBytes, freeSpaceAvailable);
   memcpy(_fromChildIOBuf+(*_fromChildIOBufNumValid), bytes, numToWrite);
   (*_fromChildIOBufNumValid) += numToWrite;
   return numToWrite;
}

void AsyncDataIO :: ResetFromChildState()
{
   _fromChildIOBuf         = NULL;
   _fromChildIOBufSize     = 0;
   _fromChildIOBufReadIdx  = NULL;
   _fromChildIOBufNumValid = NULL;
}

} // end namespace muscle
