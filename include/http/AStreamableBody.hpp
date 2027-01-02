#ifndef HTTP_ASTREAMABLE_BODY
#define HTTP_ASTREAMABLE_BODY

#include <string>
#include <cstddef>
#include <sys/types.h>

namespace http
{

class AStreamableBody
{

public:
	virtual ~AStreamableBody();

    // append data to `out` until `max_bytes`, returns read count, -1 if error, 0 if finished
	virtual ssize_t read_chunk(std::string& out, std::size_t max_bytes) = 0;

	// needed mostly for the Content-Length header
	virtual std::size_t size() const = 0;

	virtual const std::string& content_type() const = 0;
};

}

#endif
