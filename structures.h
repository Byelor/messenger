#include <string>
#include <sys/types.h>
#include <sys/socket.h> 
#include <netinet/in.h> 
#include <iostream> 
#include <unistd.h> 
#include <stdexcept>
#include <arpa/inet.h>
#include "socket_exception.h"
#include <sys/event.h>
#include <sys/time.h>
#include <fcntl.h>
#include <vector>
class UserInfo{
private:
    std::string username;
    std::string ip;
    int port;
public:
    UserInfo(std::string n, std::string i, int p) : username(n), ip(i), port(p) {}
    std::string to_string()
    {
        return std::to_string(username.size()) + username + "15" + ip + "4" + std::to_string(port);
    }
};

class Message{
    UserInfo from;
    std::string text;
    public:
    std::string to_string()
    {
        return from.to_string() + std::to_string(text.size()) + text;
    }
};

class Dialog {
private:
    Message* array;
    int count;    // текущее кол-во элементов
    int capacity; // размер выделенной памяти


        // Проверка, заполнен ли массив
    bool isFull() const {
        return count >= capacity;
    }

    // Увеличение памяти
    void reserve(int newCapacity) {
        if (newCapacity <= capacity) return;
        Message* newArray = new Message[newCapacity];
        for (int i = 0; i < count; ++i) {
            newArray[i] = std::move(array[i]);
        }
        delete[] array;
        array = newArray;
        capacity = newCapacity;
    }

public:
    // Дефолтный конструктор
    Dialog() : array(nullptr), count(0), capacity(0) {}

    // Конструктор с размером
    Dialog(int size) : count(0), capacity(size) {
        array = (size > 0) ? new Message[size] : nullptr;
    }

    // Деструктор
    ~Dialog() {
        delete[] array;
    }

    // Копирующий конструктор
    Dialog(const Dialog& other) : count(other.count), capacity(other.capacity) {
        array = new Message[capacity];
        for (int i = 0; i < count; ++i) {
            array[i] = other.array[i];
        }
    }

    // Перемещающий конструктор
    Dialog(Dialog&& other) noexcept : array(other.array), count(other.count), capacity(other.capacity) {
        other.array = nullptr;
        other.count = 0;
        other.capacity = 0;
    }

    // Оператор присваивания (копирование)
    Dialog& operator=(const Dialog& other) {
        if (this != &other) {
            delete[] array;
            count = other.count;
            capacity = other.capacity;
            array = new Message[capacity];
            for (int i = 0; i < count; ++i) {
                array[i] = other.array[i];
            }
        }
        return *this;
    }

    // Оператор присваивания (перемещение)
    Dialog& operator=(Dialog&& other) noexcept {
        if (this != &other) {
            delete[] array;
            array = other.array;
            count = other.count;
            capacity = other.capacity;
            other.array = nullptr;
            other.count = 0;
            other.capacity = 0;
        }
        return *this;
    }



    // Добавление нового элемента
    void add(const Message& msg) {
        if (isFull()) {
            reserve(capacity == 0 ? 1 : capacity * 2);
        }
        array[count++] = msg;
    }
};

