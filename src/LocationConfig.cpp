#include "LocationConfig.hpp"

LocationConfig::LocationConfig(): 
	redirect_code(0),
	is_redirect(false),
	auto_index(false)
{}

LocationConfig::~LocationConfig()
{}

	//std::vector<std::string> 			accepts_methods;
	//std::map<std::string, std::string>	cgis;

std::ostream& operator<<(std::ostream& out, const LocationConfig& location_config)
{
	out << "{"
		<< "\"path\":\"" << location_config.path << "\","
		<< "\"root\":\"" << location_config.root << "\","
		<< "\"index\":\"" << location_config.index << "\","
		<< "\"upload_store\":\"" << location_config.upload_store << "\","
		<< "\"redirect_url\":\"" << location_config.redirect_url << "\","
		<< "\"redirect_code\":" << location_config.redirect_code << ","
		<< "\"is_redirect\":" << (location_config.is_redirect ? "true" : "false") << ","
		<< "\"auto_index\":" << (location_config.auto_index ? "true" : "false") << ","
		<< "\"error_pages\":[";

	for (std::map<int, std::string>::const_iterator it = location_config.error_pages.begin();
			it != location_config.error_pages.end(); ++it)
	{
		std::map<int, std::string>::const_iterator next = it;
		++next;
		out << "["<< it->first << "," << "\""<< it->second << "\"]";
		if (next != location_config.error_pages.end())
			out << ",";
	}
	out << "],"

		<< "\"accepts_methods\":[";

	for (std::vector<std::string>::const_iterator it = location_config.accepts_methods.begin();
			it != location_config.accepts_methods.end(); ++it)
	{
		std::vector<std::string>::const_iterator next = it + 1;
		out << "\""<< *it << "\"";
		if (next != location_config.accepts_methods.end())
			out << ",";
	}
	out << "],"

		<< "\"cgis\":[";

	for (std::map<std::string, std::string>::const_iterator it = location_config.cgis.begin();
			it != location_config.cgis.end(); ++it)
	{
		std::map<std::string, std::string>::const_iterator next = it;
		++next;
		out << "[\""<< it->first << "\"," << "\""<< it->second << "\"]";
		if (next != location_config.cgis.end())
			out << ",";
	}
	out << "]}";
	return out;
}
