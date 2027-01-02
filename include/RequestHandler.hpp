#ifndef REQUESTHANDLER_HPP
#define REQUESTHANDLER_HPP

#include "http/Request.hpp"
#include "ServerConfig.hpp"
#include "http/Response.hpp"
#include "net/PollTask.hpp"

// The http::Response in the 3rd parameter should be used as the response of the handler

net::PollTask	*handle_cgi(
					const LocationConfig& location,
					const std::pair<std::string, std::string>& cgi,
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

class RequestHandler
{
public:
	
	static bool build_target(
					const LocationConfig& location,
					const http::Request& request,
					std::string& target);

};

#endif // REQUESTHANDLER_HPP
