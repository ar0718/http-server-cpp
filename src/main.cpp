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
#include <map>
#include <thread>
#include <mutex>
#include <functional>
#include <condition_variable>
#include <queue>
#include <sys/stat.h>
#include <fcntl.h>
#include <zlib.h>
using namespace std;

std::string gzip_compress(std::string& str) {
    z_stream zs{};
    deflateInit2(&zs, Z_BEST_COMPRESSION, Z_DEFLATED,
                 15 + 16,  // 15 window bits + 16 = gzip
                 8, Z_DEFAULT_STRATEGY);

    zs.next_in = (Bytef*)str.data();
    zs.avail_in = str.size();

    int ret;
    char outbuffer[32768];
    std::string outstring;

    do {
        zs.next_out = reinterpret_cast<Bytef*>(outbuffer);
        zs.avail_out = sizeof(outbuffer);

        ret = deflate(&zs, Z_FINISH);

        outstring.append(outbuffer, sizeof(outbuffer) - zs.avail_out);
    } while (ret == Z_OK);

    deflateEnd(&zs);

    return outstring;
}

class ThreadPool{
private:
  vector<thread> workers;
  queue<function<void()>> tasks;
  mutex queue_mutex;
  condition_variable condition;
  bool stop;

public:
  ThreadPool(size_t num_threads) : stop(false){
    for(int i = 0; i < num_threads; i++){
      workers.emplace_back([this]{
        while(true){
          function<void()> task;
          {
            unique_lock<mutex> lock(this->queue_mutex);
            this->condition.wait(lock, [this]{
              return this->stop || !this->tasks.empty();
            });
            if(this->stop && this->tasks.empty()) return;

            task = std:: move(this->tasks.front());
            this->tasks.pop();
          }
          task();
        }
      });
    }
  }

  template <class F>
  void enqueue(F&& f){
    {
      unique_lock<mutex> lock(this->queue_mutex);
      tasks.emplace(forward<F>(f));
    }
    condition.notify_one();
  }
  ~ThreadPool(){
    {
      unique_lock<mutex> lock(this->queue_mutex);
      stop = true;
    }
    condition.notify_all();
    for(thread &worker : workers)
      worker.join();
  }
};

void get_response(string& request, int client_fd){
    char buffer[1024];
    while(true){
        int bytes = read(client_fd, buffer, sizeof(buffer));
        if (bytes == 0) {
            break;
        } else if (bytes < 0) {
            perror("read error");
            break;
        }
        request.append(buffer, bytes);
        if (request.find("\r\n\r\n") != string::npos) break;
    }
}

void parse_request_line(const string& request,
                        string& method,
                        string& path,
                        string& version) {
    size_t pos = request.find("\r\n");
    string first_line = request.substr(0, pos);

    istringstream iss(first_line);
    iss >> method >> path >> version;
}

void parse_headers(const string& request,
                   map<string, string>& headers) {

    size_t start = request.find("\r\n") + 2;

    while (true) {
        size_t end = request.find("\r\n", start);
        if (end == string::npos || end == start) break;

        string line = request.substr(start, end - start);

        size_t colon = line.find(":");
        if (colon != string::npos) {
            string key = line.substr(0, colon);
            string value = line.substr(colon + 2); // skip ": "
            headers[key] = value;
        }

        start = end + 2;
    }
}

string parse_body(const string& request) {
    size_t pos = request.find("\r\n\r\n");
    if (pos == string::npos) return "";
    return request.substr(pos + 4);
}

void send_response(int client_fd, string& request, const string& base_dir){

    string method, path, version;
    map<string, string> headers;

    parse_request_line(request, method, path, version);
    parse_headers(request, headers);

    string response;
    string error = "HTTP/1.1 404 Not Found\r\n\r\n";
    string closed = "Connection: close";

    if(path == "/"){
        if(headers["Connection"].find("close") != std::string::npos){
            response = "HTTP/1.1 200 OK\r\n";
            response += closed;
            response += "\r\n\r\n";
        }
        else{
            response = "HTTP/1.1 200 OK\r\n";
            response += "Content-Length: 0";
            response += "\r\n\r\n";
        }
        //response += "Content-Type: text/plain\r\n";
        //response += "Content-Length: " + to_string(0) + "\r\n\r\n";
        write(client_fd, response.c_str(), response.size());
        return;
    }

    if (path.find("/echo/") == 0) {
        string text = path.substr(6);

        response = "HTTP/1.1 200 OK\r\n";
        response += "Content-Type: text/plain\r\n";

        if(headers.find("Accept-Encoding") != headers.end()){
            if(headers["Accept-Encoding"].find((std::string)"gzip") != std::string::npos){
                response += "Content-Encoding: gzip\r\n";
                text = gzip_compress(text);
            }
        }

        response += "Content-Length: " + to_string(text.size());
        if(headers["Connection"].find("close") != std::string::npos){
            response += "\r\n";
            response += closed;
        }
        response += "\r\n\r\n";
        response += text;

        write(client_fd, response.c_str(), response.size());
        return;
    }

    if(path == "/user-agent"){
        string ua = headers["User-Agent"];

        response = "HTTP/1.1 200 OK\r\n";
        response += "Content-Type: text/plain\r\n";
        response += "Content-Length: " + to_string(ua.size());
        if(headers["Connection"].find("close") != std::string::npos){
            response += "\r\n";
            response += closed;
        }
        response += "\r\n\r\n";
        response += ua;

        write(client_fd, response.c_str(), response.size());
        return;
    }

    if (method == "POST" && path.find("/files/") == 0) {
        string filename = path.substr(7);

        string full_path = base_dir;
        if (full_path.back() != '/')
            full_path += '/';
        full_path += filename;
        string body = parse_body(request);
        cout << "lllk\n";
        int fd = open(full_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) {
            string error = "HTTP/1.1 500 Internal Server Error\r\n\r\n";
            write(client_fd, error.c_str(), error.size());
            return;
        }
        write(fd, body.c_str(), body.size());
        close(fd);
        if(headers["Connection"].find("close") != std::string::npos){
            response = "HTTP/1.1 201 Created\r\n";
            response += closed;
            response += "\r\n\r\n";
        }
        else{
            response = "HTTP/1.1 201 Created\r\n\r\n";
        }
        write(client_fd, response.c_str(), response.size());
        return;
    }

    if (path.find("/files/") == 0) {
        string filename = path.substr(7); // remove "/files/"
        string full_path = base_dir + filename;

        // open file
        int fd = open(full_path.c_str(), O_RDONLY);
        if (fd < 0) {
            string error = "HTTP/1.1 404 Not Found\r\n\r\n";
            write(client_fd, error.c_str(), error.size());
            return;
        }

        struct stat st;
        fstat(fd, &st);
        size_t file_size = st.st_size;

        string body(file_size, '\0');
        read(fd, &body[0], file_size);
        close(fd);
        string response = "HTTP/1.1 200 OK\r\n";
        if(headers["Connection"].find("close") != std::string::npos){
            response += closed;
            response += "\r\n";
        }
        response += "Content-Type: application/octet-stream\r\n";
        response += "Content-Length: " + to_string(file_size) + "\r\n\r\n";

        write(client_fd, response.c_str(), response.size());

        write(client_fd, body.c_str(), body.size());

        return;
    }
    write(client_fd, error.c_str(), error.size());
}


int main(int argc, char **argv) {
    cout << unitbuf;
    cerr << unitbuf;
    string base_dir = "."; // default

    for (int i = 1; i < argc; i++) {
        string arg = argv[i];
        if (arg == "--directory" && i + 1 < argc) {
            base_dir = argv[i + 1];
        }
    }
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        cerr << "Failed to create server socket\n";
        return 1;
    }

    int reuse = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        cerr << "setsockopt failed\n";
        return 1;
    }

    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(4221);

    if (bind(server_fd, (struct sockaddr *) &server_addr, sizeof(server_addr)) != 0) {
        cerr << "Failed to bind\n";
        return 1;
    }

    if (listen(server_fd, 10) != 0) {
        cerr << "listen failed\n";
        return 1;
    }

    cout << "Server running on port 4221...\n";

    ThreadPool pool(10); 
    while (true) {
        struct sockaddr_in client_addr;
        socklen_t client_addr_len = sizeof(client_addr);

        int client_fd = accept(server_fd,
                               (struct sockaddr *) &client_addr,
                               &client_addr_len);

        if (client_fd < 0) {
            cerr << "accept failed\n";
            continue;
        }

        cout << "Client connected\n";

        pool.enqueue([client_fd, base_dir]() {
            while(true){
                std::string request;
                get_response(request, client_fd);
                if(request.size() == 0) break;
                send_response(client_fd, request, base_dir);
                if(request.find("Connection: close") != std::string::npos) break;
            }
            close(client_fd);
            cout << "Client handled by thread "
                 << this_thread::get_id() << "\n";
        });
    }

    close(server_fd);
    return 0;
}