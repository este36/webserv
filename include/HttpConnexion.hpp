#ifndef HTTP_CONNEXION_HPP
#define HTTP_CONNEXION_HPP

#include "net/PollTask.hpp"
#include "net/TCPClient.hpp"
#include "http/Response.hpp"
#include "RequestHandler.hpp"
#include "ServerConfig.hpp"
#include "RequestParser.hpp"

class HttpConnexion : public net::PollTask
{
	const ServerConfig& _server_config;
	net::TCPClient *_client;

	RequestParser _request_parser;
	http::Response _response;
	std::string _head_buffer;
	std::string _body_buffer;

	enum State
	{
		PERFORM_READ,
		PERFORM_WRITE_HEAD,
		PERFORM_WRITE_BODY,
		WAIT_FOR_CHILD_RESPONSE,
	};

	State _state;
	bool _should_close;

	RequestHandler dispatch_request(
		const http::Request& request,
		const LocationConfig *&location,
		bool& is_cgi,
		http::Response& response);

	void prepare_response();
	bool should_close() const;
	void reset();

public:
	explicit HttpConnexion(
		net::TCPClient *client,
		const ServerConfig& server_config);

	~HttpConnexion();

	net::PollTask::Result resume(short revents);
	int fd() const;
	short events() const;

	void on_child_finished(net::PollTask*);
};

#endif // HTTP_CONNEXION_HPP
