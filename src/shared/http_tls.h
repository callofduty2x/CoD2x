#ifndef HTTP_TLS_H
#define HTTP_TLS_H

#include "mongoose/mongoose.h"
#include <string>

/**
 * Starts TLS on a connected client connection.
 * verify: the certificate of the server has to be valid, for this host and signed by a trusted root. Otherwise the
 * connection ends with an error before anything is sent. Without it every certificate is accepted.
 */
void http_tls_init(struct mg_connection* c, struct mg_str host, bool verify);

/** Why the certificate was refused, empty when the connection failed for another reason. Only for verify. */
std::string http_tls_getCertificateError(struct mg_connection* c);

#endif
