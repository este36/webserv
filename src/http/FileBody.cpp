#include "http/FileBody.hpp"

namespace http
{

FileBody::FileBody(const std::string& path) : _file(path.c_str())
{
	if (_file.is_open())
	{
		_file.seekg(0, _file.end);
		_size = _file.tellg();
		_file.seekg(0, _file.beg);
	}
	else
		throw std::runtime_error("file unvalid"); // file validity should be checked before calling constructor
}

ssize_t FileBody::read_chunk(std::string& out, std::size_t max_bytes)
{
	if (_file.eof())
		return 0;

	std::size_t prev_length = out.length();

	out.resize(prev_length + max_bytes);

	_file.read(const_cast<char *>(out.data() + prev_length), max_bytes);

	std::streamsize n = _file.gcount();

	if (_file.bad() || n < 0)
	{
		out.resize(prev_length);
		return -1;
	}

	out.resize(prev_length + n);

	return static_cast<ssize_t>(n);
}

std::size_t FileBody::size() const { return _size; }

}
