#ifndef HTTP_RESPONSE_HPP
#define HTTP_RESPONSE_HPP

#include "http/MessageHead.hpp"
#include "http/AStreamableBody.hpp"
#include "ft/string_view.hpp"

namespace http
{

struct ResponseHead : public MessageHead
{
	int	status_code;

	ResponseHead();
};

std::ostream& operator<<(std::ostream& out, const ResponseHead& head);

class Response
{
	ResponseHead _head;
	// Owns the StreamableBody instance
	// NULL means no body
	AStreamableBody	*_body;

 	// immutable since we are unable to copy the body accordingly
	Response& operator=(const Response& other);
	Response(const Response& other);

public:

	// non-explicit which means `Response resp = 200;` is ok.
	Response(int status_code = 200);
	~Response();

	const ResponseHead& head() const;
	ResponseHead& head();

	// takes ownership of the new body
	void set_body(AStreamableBody *sb);

	bool is_error() const;
 	void reset();

	// update first occurence of the header with provided key
	// or create a new header with provided key and value
	void set_header(const std::string& key, const std::string& val);

	AStreamableBody *body();
	const AStreamableBody *body() const;
};

std::string reason_phrase(int status_code);
int			status_code_class(int status_code);
std::string escape_unsafe_data(const std::string& s);

}

#endif // HTTP_RESPONSE_HPP
