#ifndef SERVERCONFIG_HPP
#define SERVERCONFIG_HPP

#include "LocationConfig.hpp"
#include <string>
#include <vector>
#include <ostream>
#include <map>

struct ServerConfig
{
	ServerConfig	();
	~ServerConfig	();

	const LocationConfig *find_location(const std::string& uri_path) const;

	int 							port;
	size_t							client_max_body_size;
	std::string 					server_name;
	std::vector<LocationConfig>		location;
	std::map<int, std::string>		error_pages;			//comment: "error pages" contemplé pour tout le serveur
};

// json representation for debug purposes
std::ostream& operator<<(std::ostream& out, const ServerConfig& server_config);

#endif //SERVERCONFIG_HPP
