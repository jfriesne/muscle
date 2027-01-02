#include "dataio/FileDataIO.h"
#include "ssl/SSLSocketDataIO.h"

// keep these AFTER the MUSCLE includes, or Windows throws a fit
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/ssl.h>

namespace muscle {

SSLSocketDataIO :: SSLSocketDataIO(const ConstSocketRef & sockfd, bool blocking, bool accept)
   : TCPSocketDataIO(sockfd, blocking)
   , _isServer(accept)
   , _sslState(0)
   , _forceReadReadyFlag(false)
   , _forceWriteReadyFlag(false)
   , _ctx(NULL)
   , _ssl(NULL)
   , _numExtraBytesSent(0)
   , _shutdownCallAllowed(true)
   , _authenticationFailed(false)
{
   status_t ret;
   bool ok = false;
   ConstSocketRef tempSocket;  // yes, it's intentional that this socket will be closed as soon as we exit this scope
   if (CreateConnectedSocketPair(tempSocket, _alwaysReadWriteableSocket).IsOK(ret))  // always readable because the TCP connection will be closed and that causes select-ready-for-read
   {
      char errBuf[256];  // ERR_error_string() docs require this buffer to be at least 256 bytes long

      _ctx = SSL_CTX_new(TLS_method());
      if (_ctx)
      {
         SSL_CTX_set_mode(_ctx, SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);  // necessary because Write() does its retries from (_blockedWriteBytes)
         if (!blocking) SSL_CTX_set_mode(_ctx, SSL_MODE_ENABLE_PARTIAL_WRITE);

         _ssl = SSL_new(_ctx);
         if (_ssl)
         {
            if (SSL_set_ex_data(_ssl, 0, this) == 1)
            {
               BIO * sbio = BIO_new_socket(sockfd.GetFileDescriptor(), BIO_NOCLOSE);
               if (sbio)
               {
                  BIO_set_nbio(sbio, !blocking);
                  SSL_set_bio(_ssl, sbio, sbio);

                  if (accept) SSL_set_accept_state(_ssl);
                         else SSL_set_connect_state(_ssl);

                  ok = true;
               }
               else LogTime(MUSCLE_LOG_ERROR, "SSLSocketDataIO:  BIO_new_socket() failed!\n");
            }
            else LogTime(MUSCLE_LOG_ERROR, "SSLSocketDataIO:  SSL_CTX_set_ex_data() failed!\n");
         }
         else LogTime(MUSCLE_LOG_ERROR, "SSLSocketDataIO:  SSL_new() failed! [%s]\n", ERR_error_string(ERR_get_error(), errBuf));
      }
      else LogTime(MUSCLE_LOG_ERROR, "SSLSocketDataIO:  SSL_CTX_new() failed! [%s]\n", ERR_error_string(ERR_get_error(), errBuf));
   }
   else LogTime(MUSCLE_LOG_ERROR, "SSLSocketDataIO:  Error setting up dummy socket pair! [%s]\n", ret());

   if (ok == false) Shutdown();  // might as well clean up now
}

SSLSocketDataIO :: ~SSLSocketDataIO()
{
   Shutdown();
}

void SSLSocketDataIO :: Shutdown()
{
   if (_ssl)
   {
      if (_shutdownCallAllowed)
      {
         if (IsBlockingIOEnabled())
         {
            while((SSL_shutdown(_ssl)) == 0) {/* empty */} // Keep calling until we get either an error (-1) or a shutdown-completed value (1)
         }
         else (void) SSL_shutdown(_ssl);  // for non-blocking I/O, we aren't allowed to block, so we'll just call it once
      }

      SSL_free(_ssl);
      _ssl = NULL;
   }

   if (_ctx)
   {
      SSL_CTX_free(_ctx);
      _ctx = NULL;
   }

   _blockedWriteBytes.Clear(true);
   _numExtraBytesSent = 0;

   TCPSocketDataIO::Shutdown();
}

status_t SSLSocketDataIO :: SetPrivateKey(const char * path)
{
   if (_ssl == NULL) return B_BAD_OBJECT;

   FileDataIO fdio(muscleFopen(path, "rb"));
   return fdio.GetFile() ? SetPrivateKey(GetByteBufferFromPool(fdio)) : B_FILE_NOT_FOUND;
}

status_t SSLSocketDataIO :: SetPrivateKey(const uint8 * bytes, uint32 numBytes)
{
   return _ssl ? SetPrivateKey(GetByteBufferFromPool(numBytes, bytes)) : B_BAD_OBJECT;
}

status_t SSLSocketDataIO :: SetPrivateKey(const ConstByteBufferRef & buf)
{
   if (_ssl  == NULL) return B_BAD_OBJECT;
   if (buf() == NULL) return B_BAD_ARGUMENT;
   if (buf()->GetNumBytes() == 0) return B_BAD_DATA;  // otherwise BIO_new_mem_buf() will return NULL and we'll false report B_OUT_OF_MEMORY instead

   status_t ret;
   BIO * in = BIO_new_mem_buf((void *) buf()->GetBuffer(), buf()->GetNumBytes());
   if (in)
   {
      EVP_PKEY * pkey = PEM_read_bio_PrivateKey(in, NULL, SSL_get_default_passwd_cb(_ssl), SSL_get_default_passwd_cb_userdata(_ssl));
      if (pkey)
      {
         if (SSL_use_PrivateKey(_ssl, pkey) == 1) _privateKey = buf;
                                             else ret = B_SSL_ERROR;
         EVP_PKEY_free(pkey);
      }
      else ret = B_SSL_ERROR;

      BIO_free(in);
   }
   else ret = B_OUT_OF_MEMORY;

   return ret;
}

status_t SSLSocketDataIO :: SetPublicKeyCertificate(const char * path)
{
   if (_ssl == NULL) return B_BAD_OBJECT;

   FileDataIO fdio(muscleFopen(path, "rb"));
   return fdio.GetFile() ? SetPublicKeyCertificate(GetByteBufferFromPool(fdio)) : B_FILE_NOT_FOUND;
}

status_t SSLSocketDataIO :: SetPublicKeyCertificate(const uint8 * bytes, uint32 numBytes)
{
   return _ssl ? SetPublicKeyCertificate(GetByteBufferFromPool(numBytes, bytes)) : B_BAD_OBJECT;
}

status_t SSLSocketDataIO :: SetPublicKeyCertificate(const ConstByteBufferRef & buf)
{
   if (_ssl  == NULL) return B_BAD_OBJECT;
   if (buf() == NULL) return B_BAD_ARGUMENT;
   if (buf()->GetNumBytes() == 0) return B_BAD_DATA;  // otherwise BIO_new_mem_buf() will return NULL and we'll false report B_OUT_OF_MEMORY instead

   status_t ret;

   BIO * in = BIO_new_mem_buf((void *)buf()->GetBuffer(), buf()->GetNumBytes());
   if (in)
   {
      X509 * x509Cert = PEM_read_bio_X509(in, NULL, SSL_get_default_passwd_cb(_ssl), SSL_get_default_passwd_cb_userdata(_ssl));
      if (x509Cert)
      {
         if (SSL_use_certificate(_ssl, x509Cert) == 1) _publicKey = buf;
                                                  else ret = B_SSL_ERROR;
         X509_free(x509Cert);
      }
      else ret = B_SSL_ERROR;

      BIO_free(in);
   }
   else ret = B_OUT_OF_MEMORY;

   return ret;
}

unsigned int SSLSocketDataIO :: pskClientCallbackFunc(SSL * ssl, const char *hint, char * identity, unsigned int maxIdentityLen, unsigned char * psk, unsigned int maxPSKLen)
{
   SSLSocketDataIO * ssdio = (SSLSocketDataIO *) SSL_get_ex_data(ssl, 0);
   if (ssdio == NULL)
   {
      LogTime(MUSCLE_LOG_ERROR, "SSLSocketDataIO::pskClientCallback:  no SSLSocketDataIO object found!\n");
      return 0;
   }

   return ssdio->PSKClientCallback(hint, identity, maxIdentityLen, psk, maxPSKLen);
}

unsigned int SSLSocketDataIO :: pskServerCallbackFunc(SSL * ssl, const char *identity, unsigned char *outPSKBuf, unsigned int outPSKBufLen)
{
   SSLSocketDataIO * ssdio = (SSLSocketDataIO *) SSL_get_ex_data(ssl, 0);
   if (ssdio == NULL)
   {
      LogTime(MUSCLE_LOG_ERROR, "SSLSocketDataIO::pskServerCallback:  no SSLSocketDataIO object found!\n");
      return 0;
   }

   return ssdio->PSKServerCallback(identity, outPSKBuf, outPSKBufLen);
}

// Callback function to intercept TLS records
void SSLSocketDataIO :: msgCallbackFunc(int write_p, int version, int content_type, const void * buf, size_t len, SSL * ssl, void *)
{
   SSLSocketDataIO * ssdio = (SSLSocketDataIO *) SSL_get_ex_data(ssl, 0);
   if (ssdio) ssdio->MsgCallback(write_p, version, content_type, buf, len);
         else LogTime(MUSCLE_LOG_ERROR, "SSLSocketDataIO::msgCallback:  no SSLSocketDataIO object found!\n");
}

void SSLSocketDataIO :: MsgCallback(int write_p, int /*version*/, int content_type, const void *buf, size_t len)
{
   if ((write_p == 0)&&(content_type == SSL3_RT_ALERT)&&(len >= 2)) // Content type 21 signifies an Alert protocol message
   {
      const unsigned char * alert_msg       = (const unsigned char *)buf;
      const unsigned char alert_level       = alert_msg[0]; // 1 = warning, 2 = fatal
      const unsigned char alert_description = alert_msg[1];
      LogTime(MUSCLE_LOG_DEBUG, "SSLSocketDataIO %p received TLS Alert from Server:  Level=%u, Description=%u\n", this, alert_level, alert_description);

      if (alert_level == 2)
      {
         // 20 is bad_record_mac; 115 is unknown_psk_identity
         switch(alert_description)
         {
            case SSL3_AD_BAD_RECORD_MAC:
            case TLS1_AD_UNKNOWN_PSK_IDENTITY:
            case TLS1_AD_DECRYPT_ERROR:
               _authenticationFailed = true;
            break;

            default:
               // empty
            break;
         }
      }
   }
}

unsigned int SSLSocketDataIO :: PSKServerCallback(const char *identity, unsigned char * psk, unsigned int pskLen)
{
   if (_pskUserName != identity)
   {
      LogTime(MUSCLE_LOG_ERROR, "SSLSocketDataIO::pskServerCallback:  unrecognized user name [%s]\n", identity);
      _authenticationFailed = true;
      return 0;
   }

   const uint32 flatSize = _pskPassword.FlattenedSize();
   if (flatSize > pskLen)
   {
      LogTime(MUSCLE_LOG_ERROR, "SSLSocketDataIO::pskServerCallback:  output buffer not long enough to hold password!\n");
      _authenticationFailed = true;
      return 0;  // failure
   }

   _pskPassword.FlattenToBytes((uint8 *)psk, flatSize);
   return _pskPassword.Length();
}

unsigned int SSLSocketDataIO :: PSKClientCallback(const char * /*hint*/, char * identity, unsigned int maxIdentityLen, unsigned char * psk, unsigned int pskLen) const
{
   const uint32 unFS = _pskUserName.FlattenedSize();
   if (unFS > maxIdentityLen)
   {
      LogTime(MUSCLE_LOG_ERROR, "SSLSocketDataIO::pskClientCallback:  output buffer not long enough to hold identity!\n");
      return 0;  // failure
   }

   const uint32 pwFS = _pskPassword.FlattenedSize();
   if (pwFS > pskLen)
   {
      LogTime(MUSCLE_LOG_ERROR, "SSLSocketDataIO::pskClientCallback:  output buffer not long enough to hold password!\n");
      return 0;  // failure
   }

   _pskUserName.FlattenToBytes((uint8 *)identity, unFS);
   _pskPassword.FlattenToBytes((uint8 *)psk,      pwFS);
   return _pskPassword.Length();
}

void SSLSocketDataIO :: SetPreSharedKeyLoginInfo(const String & userName, const String & password)
{
   _pskUserName = userName;
   _pskPassword = password;
   if (_ssl)
   {
      if (_isServer) SSL_set_psk_server_callback(_ssl, pskServerCallbackFunc);
                else SSL_set_psk_client_callback(_ssl, pskClientCallbackFunc);

      SSL_set_msg_callback(_ssl, msgCallbackFunc);
   }
}

io_status_t SSLSocketDataIO :: Read(void * buffer, uint32 size)
{
   _forceReadReadyFlag = false;

   if (_ssl == NULL) return B_BAD_OBJECT;
   if (size == 0) return (int32)0;  // SSL_read() doesn't like a zero buffer-size, but the DataIO API supports it

   ERR_clear_error();  // so that any previously gathered errors won't be carried over to this SSL_read() call.
   const int32 bytes = SSL_read(_ssl, buffer, size);
   if (bytes > 0)  // yes, >0 is intentional here (per SSL_read() man page)
   {
      _sslState &= ~(SSL_STATE_READ_WANTS_READABLE_SOCKET | SSL_STATE_READ_WANTS_WRITEABLE_SOCKET);
      return bytes;
   }
   else
   {
      const int err = SSL_get_error(_ssl, bytes);
      switch(err)
      {
         case SSL_ERROR_WANT_WRITE:
            // We have to wait until our socket is writeable, and then repeat our SSL_read() call.
            _sslState &= ~SSL_STATE_READ_WANTS_READABLE_SOCKET;
            _sslState |=  SSL_STATE_READ_WANTS_WRITEABLE_SOCKET;
         return io_status_t();

         case SSL_ERROR_WANT_READ:
            // We have to wait until our socket is readable, and then repeat our SSL_read() call.
            _sslState |=  SSL_STATE_READ_WANTS_READABLE_SOCKET;
            _sslState &= ~SSL_STATE_READ_WANTS_WRITEABLE_SOCKET;
         return io_status_t();

         case SSL_ERROR_ZERO_RETURN:
            return B_END_OF_STREAM;

         default:
         {
            CheckForFatalError(err);

            const status_t en = B_ERRNO;  // this can get set by SSL_read() as a side effect, and may be informative
            LogTime(MUSCLE_LOG_DEBUG, "SSL_read() returned error code %i (ERROR_get_error()=%i B_ERRNO=[%s])\n", err, (int) ERR_get_error(), en());
            if (GetMaxLogLevel() >= MUSCLE_LOG_DEBUG) ERR_print_errors_fp(stdout);
         }
         return _authenticationFailed ? B_ACCESS_DENIED : B_SSL_ERROR;
      }
   }
}

io_status_t SSLSocketDataIO :: Write(const void * buffer, uint32 size)
{
   _forceWriteReadyFlag = false;

   if (_ssl == NULL) return B_BAD_OBJECT;
   if (size == 0) return (int32)0;  // SSL_write() doesn't like a zero buffer-size, but the DataIO API supports it

   if (_numExtraBytesSent > 0)
   {
      // These bytes were already sent by a previous call, so all we need to do now is tell the caller about it
      const uint32 numBytes = muscleMin(size, _numExtraBytesSent);
      _numExtraBytesSent -= numBytes;
      return (int32) numBytes;
   }

   // If SSL_write() previously returned a WANT_READ/WANT_WRITE error, then OpenSSL requires us to retry with the same bytes, and it
   // will fail the connection if we pass in fewer bytes than before.  Our caller might do that (eg because its bandwidth-allotment got smaller),
   // so we always retry using our own copy of the original bytes instead.
   const uint32 callerSize = size;
   const bool isRetry = (_blockedWriteBytes.GetNumBytes() > 0);
   if (isRetry)
   {
      buffer = _blockedWriteBytes.GetBuffer();
      size   = _blockedWriteBytes.GetNumBytes();
   }
   else if (IsBlockingIOEnabled() == false) size = muscleMin(size, (uint32)SSL3_RT_MAX_PLAIN_LENGTH);  // one TLS record at a time, to limit how much we might have to copy

   ERR_clear_error();  // so that any previously gathered errors won't be carried over to this SSL_write() call.
   const int32 numBytesWritten = SSL_write(_ssl, buffer, size);
   if (numBytesWritten > 0)
   {
      _sslState &= ~(SSL_STATE_WRITE_WANTS_READABLE_SOCKET | SSL_STATE_WRITE_WANTS_WRITEABLE_SOCKET);
      _blockedWriteBytes.Clear();
      if (((uint32)numBytesWritten) > callerSize)
      {
         _numExtraBytesSent = ((uint32)numBytesWritten)-callerSize;  // we can't return more than we were asked to send, so we'll report the rest later
         return (int32) callerSize;
      }
      return numBytesWritten;
   }
   else if (numBytesWritten == 0)
   {
      return (SSL_get_error(_ssl, numBytesWritten) == SSL_ERROR_ZERO_RETURN) ? B_END_OF_STREAM : B_IO_ERROR;  // connection was terminated
   }
   else
   {
      const int err = SSL_get_error(_ssl, numBytesWritten);
      if (err == SSL_ERROR_WANT_READ)
      {
         // We have to wait until our socket is readable, and then repeat our SSL_write() call.
         _sslState |=  SSL_STATE_WRITE_WANTS_READABLE_SOCKET;
         _sslState &= ~SSL_STATE_WRITE_WANTS_WRITEABLE_SOCKET;
         if (isRetry == false) MRETURN_ON_ERROR(_blockedWriteBytes.SetBuffer(size, static_cast<const uint8 *>(buffer)));
         return io_status_t();
      }
      else if (err == SSL_ERROR_WANT_WRITE)
      {
         // We have to wait until our socket is writeable, and then repeat our SSL_write() call.
         _sslState &= ~SSL_STATE_WRITE_WANTS_READABLE_SOCKET;
         _sslState |=  SSL_STATE_WRITE_WANTS_WRITEABLE_SOCKET;
         if (isRetry == false) MRETURN_ON_ERROR(_blockedWriteBytes.SetBuffer(size, static_cast<const uint8 *>(buffer)));
         return io_status_t();
      }
      else
      {
         CheckForFatalError(err);

         const status_t en = B_ERRNO;  // this can get set by SSL_write() as a side effect, and may be informative
         LogTime(MUSCLE_LOG_DEBUG, "SSL_write() returned error code %i (ERROR_get_error()=%i B_ERRNO=[%s])\n", err, (int) ERR_get_error(), en());
         if (GetMaxLogLevel() >= MUSCLE_LOG_DEBUG) ERR_print_errors_fp(stdout);
         return _authenticationFailed ? B_ACCESS_DENIED : B_SSL_ERROR;
      }
   }
}

const ConstSocketRef & SSLSocketDataIO :: GetReadSelectSocket() const
{
   // NOTE:  SSL_pending() returns the number of buffered/processed application data bytes that are available for immediate SSL_read().
   // SSL_has_pending(), OTOH, returns 1 iff there is buffered record data (not necessarily application-payload bytes!) in the SSL object and 0 otherwise.
   // Since we only need to force another call to DoInput() when application-level bytes are available, SSL_pending() is the correct test to use here.
   return ((_forceReadReadyFlag)||((_ssl)&&(SSL_pending(_ssl) > 0))) ? _alwaysReadWriteableSocket : TCPSocketDataIO::GetReadSelectSocket();
}

const ConstSocketRef & SSLSocketDataIO :: GetWriteSelectSocket() const
{
   return _forceWriteReadyFlag ? _alwaysReadWriteableSocket : TCPSocketDataIO::GetWriteSelectSocket();
}

bool SSLSocketDataIO :: WantsOnReadReadyCallback() const
{
   return ((_sslState & (SSL_STATE_WRITE_WANTS_READABLE_SOCKET)) != 0);
}

bool SSLSocketDataIO :: CanRead() const
{
   return ((_forceReadReadyFlag)||((_sslState & SSL_STATE_READ_WANTS_WRITEABLE_SOCKET) == 0));  // if SSL_read() is waiting for the socket to become readable, then we won't be doing any reads until that happens
}

void SSLSocketDataIO :: OnReadReady()
{
   if ((_sslState & SSL_STATE_WRITE_WANTS_READABLE_SOCKET) != 0)
   {
      // so that DoOutput() (and therefore SSL_write()) will be called again, even if the TCP socket's not currently writable
      _forceWriteReadyFlag = true;
   }
}

bool SSLSocketDataIO :: WantsOnWriteReadyCallback() const
{
   return ((_sslState & (SSL_STATE_READ_WANTS_WRITEABLE_SOCKET)) != 0);
}

bool SSLSocketDataIO :: CanWrite() const
{
   return ((_forceWriteReadyFlag)||((_sslState & SSL_STATE_WRITE_WANTS_READABLE_SOCKET) == 0));  // if SSL_write() is waiting for the socket to become readable, then we won't be doing any writes until that happens
}

void SSLSocketDataIO :: OnWriteReady()
{
   if ((_sslState & SSL_STATE_READ_WANTS_WRITEABLE_SOCKET) != 0)
   {
      // so that DoInput() (and therefore SSL_read()) will be called again, even if the TCP socket's not currently readable
      _forceReadReadyFlag = true;
   }
}

void SSLSocketDataIO :: CheckForFatalError(int err)
{
   switch(err)
   {
      case SSL_ERROR_SSL:
         if (SSL_get_verify_result(_ssl) != X509_V_OK) _authenticationFailed = true;
      // fall through!
      case SSL_ERROR_SYSCALL:
         _shutdownCallAllowed = false;  // per SSL_shutdown() man page
      break;

      default:
         // empty
      break;
   }
}

status_t SSLSocketDataIO :: CopyCredentialsFrom(const SSLSocketDataIO & oldIO)
{
   if (&oldIO == this) return B_NO_ERROR;  // nothing to be copied from ourself!

   if (oldIO.GetPublicKeyCertificate()()) MRETURN_ON_ERROR(SetPublicKeyCertificate(oldIO.GetPublicKeyCertificate()));
   if (oldIO.GetPrivateKey()())           MRETURN_ON_ERROR(SetPrivateKey(oldIO.GetPrivateKey()));

   const String & user = oldIO.GetPreSharedKeyUserName();
   const String & pwd  = oldIO.GetPreSharedKeyPassword();
   if ((user.HasChars())||(pwd.HasChars())) SetPreSharedKeyLoginInfo(user, pwd);

   return B_NO_ERROR;
}

} // end namespace muscle
