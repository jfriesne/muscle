/* This file is Copyright 2000-2026 Meyer Sound Laboratories Inc.  See the included LICENSE.txt file for details. */

#ifndef ZLibUtilityFunctions_h
#define ZLibUtilityFunctions_h

#ifdef MUSCLE_ENABLE_ZLIB_ENCODING

#include "message/Message.h"

namespace muscle {

class DataIO;

/** @defgroup zlibutilityfunctions The ZLibUtilityFunctions function API
 *  These functions are all defined in ZLibUtilityFunctions.h, and are stand-alone
 *  functions that give an easy-to-use, high-level way to compress and uncompress
 *  raw data and Message objects.
 *  @{
 */

/** Given some data, returns a ByteBuffer containing a compressed version of that data.
  * @param bytes Pointer to the data to compress
  * @param numBytes Number of bytes that (bytes) points to
  * @param compressionLevel The level of ZLib compression to use when creating the
  *                         compressed Message.  Should be between 0 (no compression)
  *                         and 9 (maximum compression).  Default value is 6.
  * @param addHeaderBytes If set to non-zero, the returned ByteBuffer will contain
  *                    this many additional bytes at the beginning of the byte array,
  *                    before the first compressed-data byte.  The values in these bytes
  *                    are undefined; the caller can write header data to them if desired.
  *                    Leave this set to zero if you're not sure of what you are doing.
  * @param addFooterBytes If set to non-zero, the returned ByteBuffer will contain
  *                    this many additional bytes at the end of the byte array,
  *                    after the last compressed-data byte.  The values in these bytes
  *                    are undefined; the caller can write footer data to them if desired.
  *                    Leave this set to zero if you're not sure of what you are doing.
  * @returns a reference to a compressed ByteBuffer on success, or a NULL reference on failure.
  */
ByteBufferRef DeflateByteBuffer(const uint8 * bytes, uint32 numBytes, int compressionLevel = 6, uint32 addHeaderBytes = 0, uint32 addFooterBytes = 0);

/** Given a ByteBuffer, returns a compressed version of the data.
  * @param buf a ByteBuffer to compress that you want to get a compressed version of.
  * @param compressionLevel The level of ZLib compression to use when creating the
  *                         compressed Message.  Should be between 0 (no compression)
  *                         and 9 (maximum compression).  Default value is 6.
  * @param addHeaderBytes If set to non-zero, the returned ByteBuffer will contain
  *                    this many additional bytes at the beginning of the byte array,
  *                    before the first compressed-data byte.  The values in these bytes
  *                    are undefined; the caller can write header data to them if desired.
  *                    Leave this set to zero if you're not sure of what you are doing.
  * @param addFooterBytes If set to non-zero, the returned ByteBuffer will contain
  *                    this many additional bytes at the end of the byte array,
  *                    after the last compressed-data byte.  The values in these bytes
  *                    are undefined; the caller can write footer data to them if desired.
  *                    Leave this set to zero if you're not sure of what you are doing.
  * @returns a reference to a compressed ByteBuffer (not (buf)!) on success, or a NULL reference on failure.
  */
static inline ByteBufferRef DeflateByteBuffer(const ByteBuffer & buf, int compressionLevel = 6, uint32 addHeaderBytes = 0, uint32 addFooterBytes = 0) {return DeflateByteBuffer(buf.GetBuffer(), buf.GetNumBytes(), compressionLevel, addHeaderBytes, addFooterBytes);}

/** Given a ByteBufferRef, returns a compressed version of the data.
  * @param buf reference to a ByteBuffer to compress that you want to get a compressed version of.
  * @param compressionLevel The level of ZLib compression to use when creating the
  *                         compressed Message.  Should be between 0 (no compression)
  *                         and 9 (maximum compression).  Default value is 6.
  * @param addHeaderBytes If set to non-zero, the returned ByteBuffer will contain
  *                    this many additional bytes at the beginning of the byte array,
  *                    before the first compressed-data byte.  The values in these bytes
  *                    are undefined; the caller can write header data to them if desired.
  *                    Leave this set to zero if you're not sure of what you are doing.
  * @param addFooterBytes If set to non-zero, the returned ByteBuffer will contain
  *                    this many additional bytes at the end of the byte array,
  *                    after the last compressed-data byte.  The values in these bytes
  *                    are undefined; the caller can write footer data to them if desired.
  *                    Leave this set to zero if you're not sure of what you are doing.
  * @returns a reference to a compressed ByteBuffer (not (buf())!) on success, or a NULL reference on failure.
  */
static inline ByteBufferRef DeflateByteBuffer(const ConstByteBufferRef & buf, int compressionLevel = 6, uint32 addHeaderBytes = 0, uint32 addFooterBytes = 0) {return buf() ? DeflateByteBuffer(*buf(), compressionLevel, addHeaderBytes, addFooterBytes) : ByteBufferRef();}

/** Given some compressed data, returns a ByteBuffer containing the original/uncompressed data.
  * @param bytes Pointer to the data to uncompress
  * @param numBytes Number of bytes that (bytes) points to
  * @param maxBufferSizeToAlloc if specified, then this function will error out and return B_RESOURCE_LIMIT instead of
  *                             trying to allocate a buffer larger than this amount.  Defaults to MUSCLE_NO_LIMIT.
  * @returns a reference to an uncompressed ByteBuffer on success, or a NULL reference on failure.
  */
ByteBufferRef InflateByteBuffer(const uint8 * bytes, uint32 numBytes, uint32 maxBufferSizeToAlloc = MUSCLE_NO_LIMIT);

/** Given a compressed ByteBuffer, returns the original/uncompressed version of the data.
  * @param buf a compressed ByteBuffer (eg as previously returned by DeflateByteBuffer()) that you want to get the decompressed version of.
  * @param maxBufferSizeToAlloc if specified, then this function will error out and return B_RESOURCE_LIMIT instead of
  *                             trying to allocate a buffer larger than this amount.  Defaults to MUSCLE_NO_LIMIT.
  * @returns a reference to an uncompressed ByteBuffer (not (buf)!) on success, or a NULL reference on failure.
  */
static inline ByteBufferRef InflateByteBuffer(const ByteBuffer & buf, uint32 maxBufferSizeToAlloc = MUSCLE_NO_LIMIT) {return InflateByteBuffer(buf.GetBuffer(), buf.GetNumBytes(), maxBufferSizeToAlloc);}

/** Given a reference to a compressed ByteBuffer, returns the original/uncompressed version of the data.
  * @param buf reference to a compressed ByteBuffer (eg as previously returned by DeflateByteBuffer()) that you want to get the decompressed version of.
  * @param maxBufferSizeToAlloc if specified, then this function will error out and return B_RESOURCE_LIMIT instead of
  *                             trying to allocate a buffer larger than this amount.  Defaults to MUSCLE_NO_LIMIT.
  * @returns a reference to an uncompressed ByteBuffer (not (buf())!) on success, or a NULL reference on failure.
  */
static inline ByteBufferRef InflateByteBuffer(const ConstByteBufferRef & buf, uint32 maxBufferSizeToAlloc = MUSCLE_NO_LIMIT) {return buf() ? InflateByteBuffer(*buf(), maxBufferSizeToAlloc) : ByteBufferRef();}

/** Reads raw/uncompressed data bytes from (sourceRawIO), deflates it, and writes the resulting zlib-compressed data to (destDeflatedIO).
  * This is logically equivalent to reading the source data into a buffer and then calling DeflateByteBuffer() on it, and
  * then writing all of the deflated bytes to (destDeflatedIO), but this function uses less RAM because all of the source
  * data bytes don't have to be present in RAM at the same time.
  * @note All DataIO objects should be set to blocking mode, as this is a synchronous operation.
  * @param sourceRawIO The DataIO object to read uncompressed data from
  * @param destDeflatedIO The DataIO object to write compressed data to (the data written will be equivalent to the data returned by DeflateByteBuffer())
  * @param independent If true, the generated buffer will be decompressible on its
  *                    own, not depending on any previously decompressed data.
  *                    If false, the generated buffer will only be uncompressable
  *                    if the previously Deflate()'d buffers have been reinflated
  *                    before it.  Setting this value to true will reduce the
  *                    compression efficiency, but allows for more flexibility.
  * @param numBytesToRead The number of bytes of raw data we should read from (sourceRawIO).
  *                       Note that if fewer than (this many) bytes of data can be read from (sourceRawIO) then this operation will fail.
  * @param compressionLevel The level of ZLib compression to use when creating the
  *                         compressed Message.  Should be between 0 (no compression)
  *                         and 9 (maximum compression).  Default value is 6.
  * @returns B_NO_ERROR on success, or an error code on failure.
  */
status_t ReadAndDeflateAndWrite(DataIO & sourceRawIO, DataIO & destDeflatedIO, bool independent, uint32 numBytesToRead, int compressionLevel = 6);

/** Reads zlib-compressed data (that was previously generated by ReadAndDeflateAndWrite()) from sourceDeflatedIO,
  * inflates it, writes the resulting inflated/raw data to (destInflatedIO).
  * This is logically equivalent to reading the source data into a buffer and then calling InflateByteBuffer() on it, and
  * then writing all of the inflated bytes to (destInflatedIO), but this function uses less RAM because all of the source
  * data bytes don't have to be present in RAM at the same time.
  * @note All DataIO objects should be set to blocking mode, as this is a synchronous operation.
  * @param sourceDeflatedIO The DataIO to read the zlib-compressed/deflated data from.
  * @param destInflatedIO The DataIO to write the inflated/raw data to.
  * @returns B_NO_ERROR on success, or an error code on failure.
  */
status_t ReadAndInflateAndWrite(DataIO & sourceDeflatedIO, DataIO & destInflatedIO);

/** Returns true iff the given MessageRef points to a deflated Message.
  * Returns false iff the MessageRef is NULL or not deflated.
  * @param msgRef The Message to determine the inflated/deflated status of.
  */
MUSCLE_NODISCARD bool IsMessageDeflated(const ConstMessageRef & msgRef);

/** Examines the contents of the given Message, and creates and returns a new
 *  Message that represents the same data as the given Message, but in compressed form.
 *  If the passed-in Message is already in compressed form (ie it was created by
 *  a previous call to DeflateMessage()) then a reference to the original passed-in Message
 *  is returned instead.
 *  The returned Message is guaranteed to have the same 'what' code as the passed-in Message.
 *  If there is an error (out of memory?), a NULL reference is returned.
 *  @param msgRef The Message to create a compact version of.
 *  @param compressionLevel The level of ZLib compression to use when creating the
 *                          compressed Message.  Should be between 0 (no compression)
 *                          and 9 (maximum compression).  Default value is 6.
 *  @param force If true, we will return a compressed Message even if the compressed Message's
 *               size is bigger than that of the original(!).  Otherwise, we'll return the
 *               original Message if the compression didn't actually make the Message's flattened
 *               size smaller.  Defaults to true.
 *  @return msgRef A reference to the newly generated compressed Message, or to the passed
 *                 in Message (if the compressed Message turned out to be larger than the uncompressed
 *                 one, and force was passed in as false) or a NULL reference on failure.
 */
MessageRef DeflateMessage(const MessageRef & msgRef, int compressionLevel = 6, bool force=true);

/** Same as the previous method, except this version accepts and returns a ConstMessageRef.
 *  @param msgRef The Message to create a compact version of.
 *  @param compressionLevel The level of ZLib compression to use when creating the
 *                          compressed Message.  Should be between 0 (no compression)
 *                          and 9 (maximum compression).  Default value is 6.
 *  @param force If true, we will return a compressed Message even if the compressed Message's
 *               size is bigger than that of the original(!).  Otherwise, we'll return the
 *               original Message if the compression didn't actually make the Message's flattened
 *               size smaller.  Defaults to true.
 *  @return msgRef A reference to the newly generated compressed Message, or to the passed
 *                 in Message (if the compressed Message turned out to be larger than the uncompressed
 *                 one, and force was passed in as false) or a NULL reference on failure.
 */
static inline ConstMessageRef DeflateMessage(const ConstMessageRef & msgRef, int compressionLevel = 6, bool force=true) {return DeflateMessage(CastAwayConstFromRef(msgRef), compressionLevel, force);}

/** Examines the given Message, and if it is a Message in compressed form (ie one
 *  that was previously created by DeflateMessage()), creates and returns the
 *  equivalent uncompressed Message.  If the passed-in Message was not in compressed
 *  form, then this function just returns a reference to the original passed-in Message.
 *  The returned Message is guaranteed to have the same 'what' code as the passed-in Message.
 *  Returns a NULL reference on failure (out of memory?)
 *  @param msgRef Message to examine and make an uncompressed equivalent of.
 *  @param maxBufferSizeToAlloc if specified, then this function will error out and return B_RESOURCE_LIMIT instead of
 *                              trying to allocate a buffer larger than this amount.  Defaults to MUSCLE_NO_LIMIT.
 *  @return A reference to an uncompressed Message on success, or a NULL reference on failure.
 *          (Note that in some cases the returned MessageRef may reference the same Message as
 *          the (msgRef) argument)
 */
MessageRef InflateMessage(const MessageRef & msgRef, uint32 maxBufferSizeToAlloc = MUSCLE_NO_LIMIT);

/** Same as the previous method, except this implementation takes and receives a ConstMessageRef instead.
 *  @param msgRef Message to examine and make an uncompressed equivalent of.
 *  @param maxBufferSizeToAlloc if specified, then this function will error out and return B_RESOURCE_LIMIT instead of
 *                              trying to allocate a buffer larger than this amount.  Defaults to MUSCLE_NO_LIMIT.
 *  @return A reference to an uncompressed Message on success, or a NULL reference on failure.
 *          (Note that in some cases the returned MessageRef may reference the same Message as
 *          the (msgRef) argument)
 */
static inline ConstMessageRef InflateMessage(const ConstMessageRef & msgRef, uint32 maxBufferSizeToAlloc = MUSCLE_NO_LIMIT) {return InflateMessage(CastAwayConstFromRef(msgRef), maxBufferSizeToAlloc);}

/** This is the field name that we store deflated data into when creating a compressed-Message to return from DeflateMessage(), etc. */
#define MUSCLE_ZLIB_FIELD_NAME "_zlib"

/** @} */ // end of zlibutilityfunctions doxygen group

} // end namespace muscle

#endif

#endif
