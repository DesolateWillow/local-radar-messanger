#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <stdexcept>

class ITTOPProtocol
{
private:
    inline static std::string signature_{"ITTOP"};
    inline static unsigned version_ = 1;

    std::string type_;
    std::string sender_id_;
    std::string nickname_;
    std::string payload_;

    static void valid_name(std::string_view nick)
    {
    }

public:
    ITTOPProtocol(std::string type, std::string sender_id, std::string nickname, std::string payload)
        : type_(std::move(type)),
          sender_id_(std::move(sender_id))
    {
    }
};

int main()
{
}