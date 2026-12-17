#ifndef REQUESTHANDLER_HPP
#define REQUESTHANDLER_HPP

#include "http/Request.hpp"
#include "ServerConfig.hpp"
#include "http/Response.hpp"
#include "net/PollTask.hpp"

// Location handlers receive the route selected by HttpConnexion.

typedef net::PollTask *(*RequestHandler)(
				const LocationConfig& location,
				const http::Request& request,
				http::Response& response);

net::PollTask	*handle_cgi(
					const ServerConfig& server_config,
					const http::Request& request,
					http::Response& response);

net::PollTask	*handle_delete(
					const LocationConfig& location,
					const http::Request& request,
					http::Response& response);

net::PollTask	*handle_upload(
					const LocationConfig& location,
					const http::Request& request,
					http::Response& response);

net::PollTask	*handle_get(
					const LocationConfig& location,
					const http::Request& request,
					http::Response& response);

#endif // REQUESTHANDLER_HPP
