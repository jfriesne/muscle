/* This file is Copyright 2000-2026 Meyer Sound Laboratories Inc.  See the included LICENSE.txt file for details. */

#ifndef RateLimitSessionIOPolicy_h
#define RateLimitSessionIOPolicy_h

#include "reflector/AbstractSessionIOPolicy.h"

namespace muscle {

/**
 * This policy allows you to enforce an aggregate maximum bandwidth usage for the set
 * of AbstractReflectSessionSessions that use it (for example, "this set of sessions should
 * be rate-limited to never use more than 50kB/second of bandwidth total between them").
 * Each RateLimitSessionIOPolicy object may referenced by zero or more PolicyHolders at once.
 */
class RateLimitSessionIOPolicy : public AbstractSessionIOPolicy
{
public:
   /** Constructor.
     * @param maxRate The maximum aggregate transfer rate to be enforced for all sessions
     *                that use this policy, in bytes per second.
     * @param primeBytes When the bytes first start to flow, the policy allows the first (primeBytes)
     *                   bytes to be sent out immediately, before clamping down on the flow rate.
     *                   This helps keep the policy from having to wake up the server too often,
     *                   and saves CPU time.  This parameter lets you adjust that startup-size.
     *                   Defaults to 2048 bytes; minimum size is 128 bytes.
     */
   RateLimitSessionIOPolicy(uint32 maxRate, uint32 primeBytes = 2048);

   /** Destructor. */
   virtual ~RateLimitSessionIOPolicy();

   virtual void PolicyHolderAdded(const PolicyHolder & holder);
   virtual void PolicyHolderRemoved(const PolicyHolder & holder);

   virtual void BeginIO(uint64 now);
   virtual bool OkayToTransfer(const PolicyHolder & holder);
   MUSCLE_NODISCARD virtual uint32 GetMaxTransferChunkSize(const PolicyHolder & holder);
   virtual void BytesTransferred(const PolicyHolder & holder, uint32 numBytes);
   virtual void EndIO(uint64 now);

   MUSCLE_NODISCARD virtual uint64 GetPulseTime(const PulseArgs & args);
   virtual void Pulse(const PulseArgs & args);

private:
   void UpdateTransferTally(uint64 now);
   uint32 GetCutoff() const {return _byteLimit/2;}

   uint32 _maxRate;
   uint32 _byteLimit;
   uint64 _lastTransferAt;
   uint32 _transferTally;
   uint32 _numParticipants;
   uint64 _leftoverCredit;  // fraction of a byte we've earned but not yet applied to _transferTally, in units of (1/MICROS_PER_SECOND) bytes

   DECLARE_COUNTED_OBJECT(RateLimitSessionIOPolicy);
};
DECLARE_REFTYPES(RateLimitSessionIOPolicy);

} // end namespace muscle

#endif
