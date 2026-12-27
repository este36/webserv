#ifndef HTTP_CONNEXION_HPP
#define HTTP_CONNEXION_HPP

#include "net/PollTask.hpp"
#include "net/TCPClient.hpp"
#include "http/Response.hpp"
#include "RequestHandler.hpp"
#include "ServerConfig.hpp"
#include "RequestParser.hpp"
#include "ft/string_view.hpp"


class HttpConnexion : public net::PollTask
{
	const ServerConfig&	_server_config;

	net::TCPClient 		*_client;

	RequestParser		_request_parser;
	http::Response		_response;
	const LocationConfig	*_location;
	std::string			_head_buffer;
	std::string			_body_buffer;
	bool				_should_close;

	enum State
	{
		PERFORM_READ,
		PERFORM_WRITE_HEAD,
		PERFORM_WRITE_BODY,
		WAIT_FOR_CHILD_RESPONSE,
	};

	State				_state;
	// `dispatch_request` act as the router of the server.
	// It takes a complete request, check it with the config, and returns the corresponding handler
	net::PollTask *dispatch_request(const http::Request& request, http::Response& response);

	bool should_close();
	void reset();
	void prepare_response();

public:
	explicit HttpConnexion(
				net::TCPClient *client,
				const ServerConfig& server_config);

	~HttpConnexion();

	net::PollTask::Result	resume(short revents);
	int fd() const;
	short events() const;

	void 					on_child_finished(net::PollTask*);
};

#endif // HTTP_CONNEXION_HPP
