#include <winsock2.h>
#include <ws2tcpip.h>
#include <iostream>
#include <string>
#include <cstring>
#include <sstream>
#include <thread>
#include <mutex>
#include <fstream>
#include <cctype>

// Link thư viện mạng của Windows
#pragma comment(lib, "ws2_32.lib")

std::string handle_request(const std::string& _method,const std::string& _path);
void handle_client(SOCKET _client_socket);
void print_log(const std::string& msg);
std::string read_file(const std::string& path);
std::string url_decode(const std::string& s);
void save_messages(const std::string& msg);
std::string escape_html(const std::string& res);

std::mutex log_mutex;
std::mutex file_mutex;

int main() {
    // 1. Khởi động hệ thống WinSock (Bắt buộc trên Windows)
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        std::cerr << "WSAStartup that bai!\n";
        return 1;
    }

    std::cout << "Da khoi dong WinSock thanh cong!\n";

    struct addrinfo hints, *servinfo;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags =  AI_PASSIVE;
    
    int status = getaddrinfo(NULL, "3000", &hints, &servinfo);
    
    if(status != 0){
        std::cerr <<"getaddrinfo that bai\n";
        WSACleanup();
        return 1;
    }

    SOCKET listen_socket = INVALID_SOCKET;
    struct addrinfo *p;

    for(p = servinfo; p != NULL; p= p->ai_next){
        listen_socket = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if(listen_socket == INVALID_SOCKET){
            continue;
        }
        int result = bind(listen_socket, p->ai_addr, (int)p->ai_addrlen);    
        if(result != SOCKET_ERROR){
            break;
        }
        else{
            std::cerr << "Bind that bai, ma loi: " << WSAGetLastError() << "\n";
            closesocket(listen_socket);
            continue;
        }
    }

    freeaddrinfo(servinfo);
    if(p == NULL){
        WSACleanup();
        return 1;

    }

    int listen_result = listen(listen_socket, SOMAXCONN);
    if( listen_result == SOCKET_ERROR){
        std::cout<<"Listen that bai\n";
        closesocket(listen_socket);
        WSACleanup();
        return 1;
    }

    std::cout<<"HTTP server dang chay tai http://localhost:3000...\n";

    while(true){
        SOCKET client_socket = accept(listen_socket, NULL, NULL);
        if( client_socket == INVALID_SOCKET){
            print_log("Socket của client loi \n");
            continue;
        }

        std::thread(handle_client, client_socket).detach();
    
    }

    closesocket(listen_socket);
    WSACleanup();
    return 0;
}


std::string handle_request(const std::string& _method, const std::string& _path, const std::string& _body){
    std::string _http_response, status_line, response_body, file_name;
    bool is_not_found = false;
    std::string content_type = "text/html; charset=UTF-8";

    if(_method=="GET" && _path=="/"){
            file_name = "public/index.html";
        }
        
    else if(_method =="GET" && _path=="/about"){
        file_name = "public/about.html";
        }
        
    else if(_method == "GET" && _path=="/style.css"){
        file_name = "public/style.css";
        content_type = "text/css; charset=UTF-8";
    }

    else if(_method =="POST" && _path == "/messages"){
        std::string prefix = "text=";
        if(_body.rfind(prefix, 0) == 0){
            response_body = url_decode(_body.substr(prefix.size()));

            if(response_body.find_first_not_of(" \t\r\n") == std::string::npos){
                return  "HTTP/1.1 400 Bad request\r\n"
                        "Content-Length: 0\r\n"
                        "Connection: close\r\n"
                        "\r\n";
            }

            if(response_body.length() > 500){
                return "HTTP/1.1 400 Bad request\r\n"
                        "Content-Length: 0\r\n"
                        "Connection: close\r\n"
                        "\r\n";
            }

            save_messages(response_body);
            return "HTTP/1.1 303 See Other\r\n"
                    "Location: /messages\r\n"
                    "Content-Length: 0\r\n"
                    "Connection: close\r\n"
                    "\r\n";
        }

        return  "HTTP/1.1 400 Bad Request\r\n"
                "Content-Length: 0\r\n"
                "Connection: close\r\n"
                "\r\n";
        
    }

    else if(_method =="GET" && _path =="/messages"){
        std::string m;
        {
            std::lock_guard<std::mutex> lock(file_mutex);
            m = read_file("messages.txt");
        }

        response_body = 
                "<html><head><meta charset='UTF-8'>"
                "<link rel='stylesheet' href='/style.css'>"
                "</head><body><h1>Loi nhan</h1><pre>"
                + escape_html(m) +
                "</pre></body></html>";
    }   

    else{
        file_name = "public/notFound.html";
        is_not_found = true;
        }

    if(!file_name.empty()){
        response_body = read_file(file_name);
    }

    if(!response_body.empty() && !is_not_found){
        status_line = "HTTP/1.1 200 OK";
    }

    else{
        status_line = "HTTP/1.1 404 Not Found";
    }

    _http_response = 
            status_line + "\r\n"
            "Content-Type: " + content_type + "\r\n"
            "Content-Length: " + std::to_string(response_body.length()) + "\r\n"
            "Connection: close\r\n"
            "\r\n" + response_body;

    return _http_response;
}

void handle_client(SOCKET _client_socket){
        char buffer[4096];
        int byte_received = recv(_client_socket, buffer, sizeof(buffer)-1, 0);

        if(byte_received < 0 ){
            print_log("Loi ket noi!\n");
            closesocket(_client_socket);
            return;
        }
        else if(byte_received == 0){
            print_log("Client tu ngat ket noi\n");
            closesocket(_client_socket);
            return;
        }

        buffer[byte_received] = '\0';

        std::string req(buffer);
        size_t pos = req.find("\r\n\r\n");
        std::string body;

        if(pos != std::string::npos){
            body = req.substr(pos+4);
        }

        std::ostringstream oss;
        oss<<"[Thread ID: "<<std::this_thread::get_id()<<"]\n" << buffer;
        print_log(oss.str());

        std::istringstream ss(buffer);
        std::string method, path, version;

        ss>>method>>path>>version;
        std::string http_response = handle_request(method, path, body);

        send(_client_socket, http_response.c_str(), (int)http_response.size(), 0);

        closesocket(_client_socket);
}

void print_log(const std::string& msg){
    std::lock_guard<std::mutex> lock(log_mutex);
    std::cout<<msg;
}

std::string read_file(const std::string& _file_name){
    std::ifstream file;
    file.open(_file_name);

    if (!file) {
    print_log("Khong mo duoc file: " + _file_name + "\n");
    return "";
    }

    std::string line;
    std::ostringstream oss;

    while(std::getline(file, line)){
        oss<<line<<"\n";
    }

    return oss.str();
}

std::string url_decode(const std::string& s){
    std::string result;
    for(size_t i=0; i<s.size(); i++){
        if(s[i] == '+'){
            result.push_back(' ');
        }

        else if(s[i] == '%' && i+2 < s.length()){
            std::isxdigit(static_cast<unsigned char>(s[i+1]));
            std::string hex = s.substr(i+1, 2);
            int code = std::stoi(hex, nullptr, 16);
            char c = static_cast<char>(code);
            result.push_back(c);
            i = i+2;
        }

        else{
            result.push_back(s[i]);
        }
    }

    return result;
}

void save_messages(const std::string& msg){
    std::lock_guard<std::mutex> lock(file_mutex);

    if(msg.find_first_not_of(" \t\r\n") == std::string::npos){
        return;
    }


    std::ofstream file("messages.txt", std::ios::app);
    file<< msg << '\n';
}

std::string escape_html(const std::string& s){
    std::string result ="";
    for(size_t i=0; i<s.size(); i++){
        if(s[i] == '&'){
            result += "&amp";
        }
        else if( s[i] == '<'){
            result += "&lt";
        }
        else if (s[i] == '>'){
            result += "&gt";
        }
        else{
            result += s[i];
        }
    }

    return result;
}