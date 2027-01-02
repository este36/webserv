#ifndef FILE_BODY_HPP
#define FILE_BODY_HPP

#include "http/AStreamableBody.hpp"
#include "ft/string_view.hpp"
#include <fstream>

namespace http
{

class FileBody : public AStreamableBody
{
	std::ifstream	_file;
	std::string		_content_type;
	std::size_t		_size;

public:
	// the constructor expect a valid file, the verification with `stat` should be done before
	FileBody(const std::string& path);

	ssize_t	read_chunk(std::string& out, std::size_t max_bytes);

	std::size_t size() const;

	const std::string& content_type() const;
};

}

#endif // FILE_BODY_HPP
