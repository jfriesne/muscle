/* This file is Copyright 2000-2026 Meyer Sound Laboratories Inc.  See the included LICENSE.txt file for details. */

#include "reflector/RateLimitSessionIOPolicy.h"

namespace muscle {

RateLimitSessionIOPolicy ::
RateLimitSessionIOPolicy(uint32 maxRate, uint32 primeBytes)
   : _maxRate(maxRate)
   , _byteLimit(muscleMax(primeBytes, (uint32)128))
   , _lastTransferAt(0)
   , _transferTally(0)
   , _numParticipants(0)
   , _leftoverCredit(0)
{
   // empty
}

RateLimitSessionIOPolicy ::
~RateLimitSessionIOPolicy()
{
   // empty
}

void
RateLimitSessionIOPolicy ::
PolicyHolderAdded(const PolicyHolder &)
{
   // empty
}

void
RateLimitSessionIOPolicy ::
PolicyHolderRemoved(const PolicyHolder &)
{
   // empty
}

void
RateLimitSessionIOPolicy ::
BeginIO(uint64 now)
{
   UpdateTransferTally(now);

   _lastTransferAt  = now;
   _numParticipants = 0;

   // If we aren't going to allow anyone to transfer,
   // we'll need to make sure the server wakes up so
   // we can do transfers later, after some time has passed.
   if (_transferTally>=GetCutoff()) InvalidatePulseTime();
}

uint64
RateLimitSessionIOPolicy ::
GetPulseTime(const PulseArgs & args)
{
   if ((_maxRate == 0)||(_transferTally < GetCutoff())) return MUSCLE_TIME_NEVER;

   // Schedule a pulse for when we estimate _transferTally will sink to just below the cutoff, since that is when OkayToTransfer() will
   // start returning true again.  We round up, so that we won't wake up slightly too early and then have to spin until the time arrives.
   const uint64 creditNeeded = ((((uint64)(_transferTally-GetCutoff()))+1)*MICROS_PER_SECOND)-_leftoverCredit;
   return args.GetCallbackTime()+((creditNeeded+(_maxRate-1))/_maxRate);
}

void
RateLimitSessionIOPolicy ::
Pulse(const PulseArgs & args)
{
   TCHECKPOINT;
   UpdateTransferTally(args.GetCallbackTime());
   _lastTransferAt = args.GetCallbackTime();  // avoid double-counting the already-elapsed time, if Pulse() should somehow get called more than once between calls to BeginIO()
}

void
RateLimitSessionIOPolicy ::
UpdateTransferTally(uint64 now)
{
   if (_maxRate > 0)
   {
      uint64 credit = (_lastTransferAt > 0) ? SaturatingUnsignedMultiply(now-_lastTransferAt, (uint64)_maxRate) : ((uint64)-1);
      credit = WillUnsignedAddOverflow(credit, _leftoverCredit) ? ((uint64)-1) : (credit+_leftoverCredit);

      const uint64 newBytesAvailable = credit/MICROS_PER_SECOND;
      if (_transferTally > newBytesAvailable)
      {
         _transferTally -= (uint32) newBytesAvailable;
         _leftoverCredit = credit%MICROS_PER_SECOND;  // remember the fractional byte, so that frequent calls to this method won't lose it
      }
      else
      {
         _transferTally  = 0;
         _leftoverCredit = 0;
      }
   }
   else _transferTally = MUSCLE_NO_LIMIT;  // disable all writing by pretending we just wrote a whole lot
}

bool
RateLimitSessionIOPolicy ::
OkayToTransfer(const PolicyHolder &)
{
   if ((_maxRate > 0)&&(_transferTally < GetCutoff()))
   {
      _numParticipants++;
      return true;
   }
   else return false;
}

uint32
RateLimitSessionIOPolicy ::
GetMaxTransferChunkSize(const PolicyHolder &)
{
   MASSERT(_numParticipants>0, "RateLimitSessionIOPolicy::GetMax: no participants!?!?");
   return (_transferTally<_byteLimit)?(((_numParticipants-1)+(_byteLimit-_transferTally))/_numParticipants):0;
}

void
RateLimitSessionIOPolicy ::
BytesTransferred(const PolicyHolder &, uint32 numBytes)
{
   if (WillUnsignedAddOverflow(_transferTally, numBytes)) _transferTally = MUSCLE_NO_LIMIT;  // paranoia
                                                     else _transferTally += numBytes;
}

void
RateLimitSessionIOPolicy ::
EndIO(uint64)
{
   // empty
}

} // end namespace muscle
