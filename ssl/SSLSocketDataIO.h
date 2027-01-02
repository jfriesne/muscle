/* This file is Copyright 2000-2026 Meyer Sound Laboratories Inc.  See the included LICENSE.txt file for details. */

#ifndef MuscleSSLSocketDataIO_h
#define MuscleSSLSocketDataIO_h

#include "dataio/TCPSocketDataIO.h"
#include "util/ByteBuffer.h"
#include "util/String.h"

// forward declarations to avoid having to drag OpenSSL headers in here
typedef struct ssl_ctx_st SSL_CTX;
typedef struct ssl_st     SSL;

namespace muscle {

/** This class lets you communicate over a TCP socket with SSL encryption enabled on it.
  * @note If you simply want to enable SSL on all your TCP connections, the easiest way
  *       to do that is to recompile MUSCLE with the -DMUSCLE_ENABLE_SSL compiler argument,
  *       and then call either SetSSLPublicKeyCertificate() or SetSSLPrivateKey() on your
  *       ReflectServer and/or MessageTransceiverThread object(s).  Then the MUSCLE event loop
  *       will transparently insert the SSL layer for you.  Alternatively, creating the
  *       SSLSocketDataIO objects objects explicitly in your own code will also work
  *       and may be necessary in cases where only certain sessions should use SSL.
  */
class SSLSocketDataIO : public TCPSocketDataIO
{
public:
   /**
    * Constructor.
    * @param sockfd The socket to use.
    * @param blocking If true, the socket will be set to blocking mode; otherwise non-blocking
    * @param accept True iff the SSL logic should be put into "accept-connection" mode, or false for "outgoing-connection" mode.
    */
   SSLSocketDataIO(const ConstSocketRef & sockfd, bool blocking, bool accept);

   /** Destructor. */
   virtual ~SSLSocketDataIO();

   /** Adds a certification to use for this session.
     * @param certFilePath File path of the certificate file to use.
     * @returns B_NO_ERROR on success, or an error code on failure (couldn't find file?)
     */
   status_t SetPublicKeyCertificate(const char * certFilePath);

   /** Same as above, except instead of reading the certificate from a
     * file, the certificate is read from memory.
     * @param bytes The array containing the certificate (ie the contents of a .pub file)
     * @param numBytes The number of bytes that (bytes) points to.
     * @returns B_NO_ERROR on success, or an error code on failure.
     */
   status_t SetPublicKeyCertificate(const uint8 * bytes, uint32 numBytes);

   /** Same as above, except instead of reading from a raw array we read from a ConstByteBufferRef.
     * @param publicKeyFile The bytes to read from.  We will retain a reference to this buffer.
     * @returns B_NO_ERROR on success, or an error code on failure.
     */
   status_t SetPublicKeyCertificate(const ConstByteBufferRef & publicKeyFile);

   /** Returns the contents of our current public key certificate, or a NULL ref if we don't have one. */
   const ConstByteBufferRef & GetPublicKeyCertificate() const {return _publicKey;}

   /** Adds a private key to use for this session.
     * @param privateKeyFilePath File path of the private key file to use.
     * @returns B_NO_ERROR on success, or an error code on failure (couldn't find file?)
     * @note Typically on the server side you'll want to call both SetPrivateKey() *and*
     *       SetPublicKeyCertificate() on your SSLSocketDataIO object.  The same
     *       file data can be passed to both (assuming the file in question contains
     *       both a PRIVATE key section and a CERTIFICATE section)
     */
   status_t SetPrivateKey(const char * privateKeyFilePath);

   /** Same as above, except instead of reading the private key from a
     * file, the private key is read from memory.
     * @param bytes The array containing the private key (ie the contents of a .pem file)
     * @param numBytes The number of bytes that (bytes) points to.
     * @returns B_NO_ERROR on success, or an error code on failure.
     * @note Typically on the server side you'll want to call both SetPrivateKey() *and*
     *       SetPublicKeyCertificate() on your SSLSocketDataIO object.  The same
     *       file data can be passed to both (assuming the file in question contains
     *       both a PRIVATE key section and a CERTIFICATE section)
     */
   status_t SetPrivateKey(const uint8 * bytes, uint32 numBytes);

   /** Same as above, except instead of reading from a raw array we read from a ConstByteBufferRef.
     * @param privateKeyFile The bytes to read from.  We will retain a reference to this buffer.
     * @returns B_NO_ERROR on success, or an error code on failure.
     */
   status_t SetPrivateKey(const ConstByteBufferRef & privateKeyFile);

   /** Returns the contents of our current private key, or a NULL ref if we don't have one. */
   const ConstByteBufferRef & GetPrivateKey() const {return _privateKey;}

   /** Call this to set up this session to use a Pre-Shared-Key authentication with
     * the specified username and password.
     * @param userName the username to send (on the client side) or require (on the server side)
     * @param password the username to send (on the client side) or require (on the server side)
     */
   void SetPreSharedKeyLoginInfo(const String & userName, const String & password);

   /** Returns the pre-shared-key's username, as was previously passed to SetPreSharedKeyLoginInfo().
     * Default value is an empty string.
     */
   MUSCLE_NODISCARD const String & GetPreSharedKeyUserName() const {return _pskUserName;}

   /** Returns the pre-shared-key's password, as was previously passed to SetPreSharedKeyLoginInfo().
     * Default value is an empty string.
     */
   MUSCLE_NODISCARD const String & GetPreSharedKeyPassword() const {return _pskPassword;}

   /** Returns true if an authentication failure was detected. */
   MUSCLE_NODISCARD bool DidAuthenticationFail() const {return _authenticationFailed;}

   /** Convenience method:  Makes our SSL credentials be the same as the ones held by (oldIO)
     * @param oldIO an SSLSocketDataIO whose credentials we should also use.
     * @returns B_NO_ERROR on sucess, or some other value on failure.
     */
   status_t CopyCredentialsFrom(const SSLSocketDataIO & oldIO);

   // Our implementation of the DataIO API
   MUSCLE_NODISCARD virtual const ConstSocketRef & GetReadSelectSocket() const;
   MUSCLE_NODISCARD virtual const ConstSocketRef & GetWriteSelectSocket() const;
   virtual io_status_t Read(void *buffer, uint32 size);
   virtual io_status_t Write(const void *buffer, uint32 size);
   virtual void Shutdown();
   MUSCLE_NODISCARD virtual bool WantsOnReadReadyCallback() const;
   MUSCLE_NODISCARD virtual bool WantsOnWriteReadyCallback() const;
   MUSCLE_NODISCARD virtual bool CanRead() const;
   MUSCLE_NODISCARD virtual bool CanWrite() const;
   virtual void OnReadReady();
   virtual void OnWriteReady();

private:
   static unsigned int pskClientCallbackFunc(SSL * ssl, const char *hint, char * identity, unsigned int maxIdentityLen, unsigned char * psk, unsigned int maxPSKLen);
   static unsigned int pskServerCallbackFunc(SSL * ssl, const char *identity, unsigned char *outPSKBuf, unsigned int outPSKBufLen);
   static void msgCallbackFunc(int write_p, int version, int content_type, const void *buf, size_t len, SSL *ssl, void *arg);

   unsigned int PSKServerCallback(const char *identity, unsigned char * psk, unsigned int pskLen);
   unsigned int PSKClientCallback(const char * hint, char * identity, unsigned int maxIdentityLen, unsigned char * psk, unsigned int pskLen) const;
   void MsgCallback(int write_p, int version, int content_type, const void *buf, size_t len);

   void CheckForFatalError(int err);

   const bool _isServer;  // true iff accept was passed in as true in our ctor

   enum {
      SSL_STATE_READ_WANTS_READABLE_SOCKET   = 0x01,
      SSL_STATE_READ_WANTS_WRITEABLE_SOCKET  = 0x02,
      SSL_STATE_WRITE_WANTS_READABLE_SOCKET  = 0x04,
      SSL_STATE_WRITE_WANTS_WRITEABLE_SOCKET = 0x08
   };
   uint32 _sslState;

   bool _forceReadReadyFlag;
   bool _forceWriteReadyFlag;

   ConstSocketRef _alwaysReadWriteableSocket;  // this dummy socket will ALWAYS select as ready-for-read and ready-for-write!

   ConstByteBufferRef _publicKey;
   ConstByteBufferRef _privateKey;

   String _pskUserName;
   String _pskPassword;

   SSL_CTX * _ctx;
   SSL     * _ssl;

   ByteBuffer _blockedWriteBytes;  // copy of the bytes we passed to SSL_write() when it last returned a WANT_READ/WANT_WRITE error, or empty if there is no write to retry
   uint32 _numExtraBytesSent;      // how many bytes SSL_write() has already sent that the caller of Write() doesn't know about yet

   bool _shutdownCallAllowed;
   bool _authenticationFailed;

   DECLARE_COUNTED_OBJECT(SSLSocketDataIO);
};
DECLARE_REFTYPES(SSLSocketDataIO);

} // end namespace muscle

#endif
