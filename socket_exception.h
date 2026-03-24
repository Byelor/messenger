#pragma once
#include <string>

class socket_exception : public std::runtime_error{
public:
    socket_exception(const std::string& message) : runtime_error(message){}
};