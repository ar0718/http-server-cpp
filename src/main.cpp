#include <iostream>
#include <cstdlib>
#include <string>
#include <sstream>
#include <cstring>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>


void get_response(std::string& request, int client_fd){
  char buffer[1024];
  while(true){
    int bytes = read(client_fd, buffer, sizeof(buffer));
    if(bytes <= 0) break;
    request.append(buffer, bytes);
    if (request.find("\r\n\r\n") != std::string::npos) break;
  }
}

void parser(std:: string& request, std:: string& method, std:: string& path, std:: string& version){
  size_t pos = request.find("\r\n");
  std::string first_line = request.substr(0, pos);
  // parse it
  std::istringstream iss(first_line);

  iss >> method >> path >> version;
}

void send_respone(int client_fd, std:: string& request){
  std:: string response = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: ";
  std:: string error = "HTTP/1.1 404 Not Found\r\n\r\n";
  std:: string method, path, version, text;
  parser(request, method, path, version);
  if(path.size() == 1){
    response = "HTTP/1.1 200 OK\r\n\r\n";
    write(client_fd, response.c_str(), response.size());
    return;
  }
  if (path.find("echo") != std::string::npos) {
    size_t pos = path.find("echo/");
    pos += 5;
    text = path.substr(pos);
    response.append(std:: to_string(text.size()));
    response.append("\r\n\r\n");
    response.append(text);
    write(client_fd, response.c_str(), response.size());
  }
  else{
    write(client_fd, error.c_str(), error.size());
  }
}

int main(int argc, char **argv) {
  // Flush after every std::cout / std::cerr
  std::cout << std::unitbuf;
  std::cerr << std::unitbuf;
  
  // You can use print statements as follows for debugging, they'll be visible when running tests.
  std::cout << "Logs from your program will appear here!\n";

  //TODO: Uncomment the code below to pass the first stage
  
  int server_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (server_fd < 0) {
   std::cerr << "Failed to create server socket\n";
   return 1;
  }
  
  // Since the tester restarts your program quite often, setting SO_REUSEADDR
  // ensures that we don't run into 'Address already in use' errors
  int reuse = 1;
  if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
    std::cerr << "setsockopt failed\n";
    return 1;
  }
  
  struct sockaddr_in server_addr;
  server_addr.sin_family = AF_INET;
  server_addr.sin_addr.s_addr = INADDR_ANY;
  server_addr.sin_port = htons(4221);
  
  if (bind(server_fd, (struct sockaddr *) &server_addr, sizeof(server_addr)) != 0) {
    std::cerr << "Failed to bind to port 4221\n";
    return 1;
  }
  
  int connection_backlog = 5;
  if (listen(server_fd, connection_backlog) != 0) {
    std::cerr << "listen failed\n";
    return 1;
  }
  
  struct sockaddr_in client_addr;
  int client_addr_len = sizeof(client_addr);
  
  std::cout << "Waiting for a client to connect...\n";
  
  int client_fd = accept(server_fd, (struct sockaddr *) &client_addr, (socklen_t *) &client_addr_len);
  std::cout << "Client connected\n";
  
  // to get the response
  std:: string request;
  get_response(request, client_fd);

  // to send response
  send_respone(client_fd, request);

  close(server_fd);

  return 0;
}
