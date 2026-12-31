#include "CGI/CGIHandler.hpp"
#include "HttpConnexion.hpp"
#include "LocationConfig.hpp"
#include "RequestHandler.hpp"
#include "ft/utils.hpp"
#include "net/Fd.hpp"
#include <iostream>
#include <unistd.h>  				//fork, pipe, dup2, execve
#include <sys/wait.h>				//waitpid
#include <cerrno>					//errno
#include <signal.h>

// Kill le child si le processus père est détruit avant que le child ne se termine. 
//Cela évite les processus zombies.
void  CGIHandler::_kill_child()
{
	if (_child_pid > 0)
	{
		kill(_child_pid, SIGKILL);
		waitpid(_child_pid, NULL, 0);
		_child_pid = -1;
	}
}

// Retourne la LocationConfig la plus spécifique (préfixe le plus long) qui correspond à l'URI.
// Retourne NULL si aucune location ne correspond.
const LocationConfig *_find_location( const ServerConfig &serverConfig, const std::string &uri_path)
{
	const LocationConfig *match = NULL;
	size_t longest_match = 0;

	for (size_t i = 0; i < serverConfig.location.size(); ++i)
	{
		const LocationConfig &current_loc = serverConfig.location[i];
		const std::string &loc_path = current_loc.path;

		if (loc_path.empty() || uri_path.empty()) 					//comment: Si l'un des deux est vide, on ne peut pas faire de correspondance
			continue;

		if (uri_path.length() < loc_path.length()) 					//comment: Si l'URI est plus courte que le chemin de la location, on ne peut pas faire de correspondance
			continue;

		if (uri_path.compare(0, loc_path.length(), loc_path) != 0)//comment: Si l'URI ne commence pas par le chemin de la location, on ne peut pas faire de correspondance
			continue;

		const bool path_boundary =						//comment: Vérifie si la correspondance est sur une frontière de chemin (ex: /cgi-bin/ vs /cgi-bin/script.py)
			uri_path.length() == loc_path.length()
			|| loc_path[loc_path.length() - 1] == '/'
			|| uri_path[loc_path.length()] == '/';

		if (path_boundary && loc_path.length() > longest_match)
		{
			match = &current_loc;
			longest_match = loc_path.length();
		}
	}

	return match;
}


/* 
	CGIHandler est un PollTask qui gère l'exécution d'un script CGI.
	Il crée un processus fils pour exécuter le script, redirige les entrées/sorties via pipes.
*/
CGIHandler::CGIHandler(const http::Request &request, http::Response &response)
    : _request(request)
    , _response(response)
	, _pipe_in()
	, _pipe_out()
	, _child_pid(-1)
	, _child_finished(false)
	, _body_offset(0)
{}

CGIHandler *CGIHandler::create(	const 	http::Request 	&request,
										http::Response 	&response,
								const 	std::string 	&script_path,
								const 	std::string 	&interpreter)
{
	CGIHandler *handler = new CGIHandler(request, response);
	if (!handler->_execute_cgi(script_path, interpreter))
	{
		response.head().status_code = 500;
		delete handler;

		return NULL;
	}
	return handler;
}

CGIHandler::~CGIHandler()
{
	_kill_child();

	_pipe_in.reset();
	_pipe_out.reset();
}

/*
Resume() est appelé par le Poller pour gérer les événements sur le pipe de sortie du CGI. 
Il lit les données du pipe et les stocke dans _output_buffer. Quand le pipe est fermé 
(le fils a fini d'écrire), il parse la sortie du CGI et construit la réponse HTTP.
*/
net::PollTask::Result CGIHandler::resume(short revents)
{
	if (_pipe_in.get() != -1 && (revents & POLLOUT)) 																//On peut ecrire dans le pipe d'entrée du CGI (le fils lit depuis ce pipe)?
	{
		ssize_t bytes_written = write(	_pipe_in.get(), 
										_request.body.c_str() + _body_offset,
										_request.body.size() - _body_offset);
		
		if (bytes_written < 0)
		{
			if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)											//comment: Si le pipe est plein, on attend la prochaine fois que le pipe sera prêt à être écrit
				return Result(net::PollTask::WAIT);
			
			_response.head().status_code 	= 500;
			_child_finished 				= true;

			if (_pipe_in.get() != -1)
				_pipe_in.reset();

			_kill_child();
			return Result(net::PollTask::FINISHED);
		}

		if (bytes_written > 0)
			_body_offset += bytes_written;

		if (_body_offset >= _request.body.size())
		    _pipe_in.reset();

		return Result(net::PollTask::WAIT);
	}

	if (_child_finished)
		return net::PollTask::FINISHED;

	if (revents & (POLLIN | POLLHUP))
	{
		char 		buffer[4096];
		ssize_t 	bytes_read = read(_pipe_out.get(), buffer, sizeof(buffer)); 						//comment: lire le pipe de sortie du CGI (le fils écrit dans ce pipe, le père lit)

		if (bytes_read < 0)
		{
			if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)								//comment: Si le pipe est vide, on attend la prochaine fois que le pipe sera prêt à être lu
				return Result(net::PollTask::WAIT);

			_response.head().status_code 	= 500;
			_child_finished 				= true;

			_kill_child();

			return Result(net::PollTask::FINISHED);
		}
		else if (bytes_read == 0)																		//comment: Si le pipe est fermé (le fils a fini d'écrire), on parse la sortie du CGI et on construit la réponse HTTP
		{
			_child_finished = true;
			int status;
			pid_t ret = waitpid(_child_pid, &status, 0);
			_child_pid = -1;

			if (ret == -1 || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
			{
				_response.head().status_code = 500;
				return Result(net::PollTask::FINISHED);
			}

			size_t header_end = _output_buffer.find("\r\n\r\n");
			size_t separator_size = 4;
			if (header_end == std::string::npos)
			{
				header_end = _output_buffer.find("\n\n");
				separator_size = 2;
			}
			if (header_end == std::string::npos)
			{
				_response.head().status_code = 500;
				return Result(net::PollTask::FINISHED);
			}

			std::string headers_raw = _output_buffer.substr(0, header_end);
			std::string body        = _output_buffer.substr(header_end + separator_size);

			int  status_code       = 200;
			bool has_content_type  = false;

			size_t pos = 0;
			while (pos < headers_raw.size())
			{
				size_t line_end = headers_raw.find("\r\n", pos);
				if (line_end == std::string::npos)
				{
					line_end = headers_raw.find("\n", pos);
					if (line_end == std::string::npos)
						line_end = headers_raw.size();
				}

				std::string line = headers_raw.substr(pos, line_end - pos);
				if (line_end < headers_raw.size() && headers_raw[line_end] == '\r')
					pos = line_end + 2;
				else
					pos = line_end + (line_end < headers_raw.size() ? 1 : 0);

				if (line.empty())
					continue;

				size_t colon_pos = line.find(':');
				if (colon_pos == std::string::npos)
					continue;

				std::string header_name  = line.substr(0, colon_pos);
				std::string header_value = line.substr(colon_pos + 1);

				// Trim de nombre y valor
				size_t s = header_name.find_first_not_of(" \t");
				size_t e = header_name.find_last_not_of(" \t");
				header_name  = (s == std::string::npos) ? "" : header_name.substr(s, e - s + 1);

				s = header_value.find_first_not_of(" \t");
				e = header_value.find_last_not_of(" \t");
				header_value = (s == std::string::npos) ? "" : header_value.substr(s, e - s + 1);

				std::string lower = ft::to_lower(header_name);

				if (lower == "status")
				{
					// Parsear "201 Created" → 201
					int code = 0;
					size_t i = 0;
					while (i < header_value.size() && header_value[i] >= '0' && header_value[i] <= '9')
					{
						code = code * 10 + (header_value[i] - '0');
						++i;
					}
					if (i >= 3 && code >= 100 && code <= 599)
						status_code = code;

					continue;
				}

				if (lower == "content-type")
					has_content_type = true;

				_response.head().headers.push_back(std::make_pair(header_name, header_value));
			}

			if (!has_content_type)
				_response.head().headers.push_back(std::make_pair("Content-Type", "text/html"));

			_response.head().status_code = status_code;
			_response.set_body(new http::PlainBody(body));

			return Result(net::PollTask::FINISHED);

		}
		else																							//comment: Si on a lu des données, on les ajoute à _output_buffer et on continue à attendre la prochaine fois que le pipe sera prêt à être lu
		{
			_output_buffer.append(buffer, bytes_read);

			return Result(net::PollTask::WAIT);
		}
	}
	return Result(net::PollTask::WAIT);
}


/*
Retourne le descripteur de fichier du pipe de sortie du CGI. 
Le Poller utilise ce descripteur pour surveiller les événements sur le pipe.

	Si fils finit: return -1 (le Poller ne surveille plus le pipe)
	
	Si _pipe_in est ouvert (le fils lit depuis ce pipe), 
	on retourne le descripteur de ce pipe (le Poller surveille POLLOUT)
	
	Sinon (le fils écrit dans le pipe de sortie), 
	on retourne le descripteur du pipe de sortie (le Poller surveille POLLIN)
*/
int CGIHandler::fd() const
{
	if (_child_finished)
    	return -1;

	if (_pipe_in.get() != -1)
		return _pipe_in.get();

	return _pipe_out.get();
}

/*	
Retourne les événements que le Poller doit surveiller sur le pipe de sortie du CGI.

	Si _child_finished
	return 0 (aucun événement à surveiller)

	Si _pipe_in est ouvert (le fils lit depuis ce pipe)
	on surveille POLLOUT (le pipe est prêt à être écrit)

	Sinon (le fils écrit dans le pipe de sortie)
	on surveille POLLIN (le pipe est prêt à être lu)
*/
short CGIHandler::events() const
{
	if (_child_finished)
    	return 0;

	if (_pipe_in.get() != -1)
		return POLLOUT;
	else
		return POLLIN;
}

// Cette fonction est appelée par le RequestHandler pour créer un 
// CGIHandler pour gérer l'exécution d'un script CGI.
net::PollTask *handle_cgi(const ServerConfig& server_config,
                          const http::Request& request,
                          http::Response& response)
{
	const LocationConfig *location = _find_location(server_config, request.head.uri.path);
	if (!location || location->cgis.empty())
	{
		response.head().status_code = 404;
		return NULL;
	}

	std::map<std::string, std::string>::const_iterator cgi  = location->cgis.find(
		ft::get_file_extension(request.head.uri.path)
	);
	if (cgi == location->cgis.end())
	{
		response.head().status_code = 404;
		return NULL;
	}

	std::string script_path;

	if (!RequestHandler::build_target(*location, request, script_path))
	{
		response.head().status_code = 500;
		return NULL;
	}

	if (access(script_path.c_str(), F_OK) != 0)								//comment: Vérifie si le script existe, sinon retourne 404
	{
		response.head().status_code = 404;
		return NULL;
	}
	else if (access(script_path.c_str(),R_OK) != 0)						//comment: Vérifie si le script est lisible, sinon retourne 403
	{
		response.head().status_code = 403;
		return NULL;
	}

	std::map<std::string, std::string>::const_iterator it = location->cgis.find(request.head.uri.get_extension());
	if (it == location->cgis.end())
		return NULL;


	std::string interpreter = it->second;

	return CGIHandler::create(request, response, script_path, interpreter);
}

// Cette fonction vérifie si l'URI de la requête correspond à une location configurée pour le CGI. 
// Si c'est le cas, elle retourne true, sinon false. Le RequestHandler utilise cette fonction pour
// déterminer si la requête doit être traitée par le CGIHandler.
bool CGIHandler::_execute_cgi(const std::string &script_path, const std::string &interpreter)
{
	int		pipe_in[2];
	int 	pipe_out[2];

	if (pipe(pipe_in) < 0)
		return false;
	if (pipe(pipe_out) < 0)
	{
		close(pipe_in[0]);
		close(pipe_in[1]);
		return false;
	}

	_child_pid = fork();

	if (_child_pid < 0)
	{
		close(pipe_in[0]);
		close(pipe_in[1]);

		close(pipe_out[0]);
		close(pipe_out[1]);
		return false;
	}

	if (_child_pid == 0)
	{
		dup2(pipe_in[0], STDIN_FILENO);
		dup2(pipe_out[1], STDOUT_FILENO);	

		close(pipe_in[0]);
		close(pipe_in[1]);

		close(pipe_out[0]);
		close(pipe_out[1]);

		std::string env_path 		= "PATH=/usr/local/bin:/usr/bin:/bin"; 							//comment: forme asinchrone
		
		std::string env_method_str 	= "REQUEST_METHOD=";
		if (_request.head.method == http::METHOD_GET)
			env_method_str 			+= "GET";
		else if (_request.head.method == http::METHOD_POST)
			env_method_str 			+= "POST";
		else if (_request.head.method == http::METHOD_DELETE)
			env_method_str 			+= "DELETE";
		else
			env_method_str 			+= "UNKNOWN";
		

		std::string env_query 		= "QUERY_STRING=" + _request.head.uri.query;
		std::string env_gateway 	= "GATEWAY_INTERFACE=CGI/1.1";
		std::string env_script 		= "SCRIPT_FILENAME=" + script_path;
		std::string env_redirect 	= "REDIRECT_STATUS=200"; 

		std::string env_length 		= "CONTENT_LENGTH=";
		if (_request.head.method == http::METHOD_POST)
			env_length += ft::to_string(_request.body.size());

		std::string env_type 		= "CONTENT_TYPE=";
		for (http::Headers::const_iterator it = _request.head.headers.begin();
			 it != _request.head.headers.end(); ++it)
		{
			if (ft::to_lower(it->first) == "content-type")
			{
				env_type += it->second;
				break;
			}
		}

		char *envp[] = 
		{
			const_cast<char*>(env_path.c_str()),
			const_cast<char*>(env_method_str.c_str()),
			const_cast<char*>(env_query.c_str()),
			const_cast<char*>(env_length.c_str()),
			const_cast<char*>(env_type.c_str()),
			const_cast<char*>(env_gateway.c_str()),
			const_cast<char*>(env_script.c_str()),
			const_cast<char*>(env_redirect.c_str()),
			NULL
		};																							//comment: je fais const_cast<char*> pour convertir std::string en char* car execve attend un tableau de char* pour les variables d'environnement.

        char *argv[] =
		{
            const_cast<char*>(interpreter.c_str()),
            const_cast<char*>(script_path.c_str()),
            NULL
        };

		if (signal(SIGPIPE, SIG_DFL) == SIG_ERR) 													//comment: réinitialiser le signal SIGPIPE à son comportement par défaut dans le processus fils
		{
			std::cerr << "Failed to reset SIGPIPE signal" << std::endl;
			_exit(1);
		}

		execve(interpreter.c_str(), argv, envp);

		_exit(127);
	}

	close(pipe_in[0]);  																			//comment: fermer les pipes inutiles. extreme de lecture du pipe d'entrée (le père n'en a pas besoin)
	close(pipe_out[1]);																				//comment: Cerramos el extremo de escritura del pipe de entrada (el hijo lo usa)

																	
	if (_request.head.method == http::METHOD_GET || _request.head.method == http::METHOD_DELETE) 	//comment: si c'est un GET ou DELETE, on ferme le pipe d'entrée.
	    close(pipe_in[1]);
	else
	{
		_pipe_in.reset(pipe_in[1]); 																// Pour POST, on garde le pipe ouvert pour écrire le body de la requête dans le pipe d'entrée du CGI, en resume().
		_pipe_in.set_non_blocking();
	}
	_pipe_out.reset(pipe_out[0]);
	_pipe_out.set_non_blocking();

	return true;
}

