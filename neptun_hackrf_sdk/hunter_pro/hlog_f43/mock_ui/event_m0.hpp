#pragma once
#include "ui_mock.hpp"
// HOST mock only; real constructor/destructor and dispatch checked against SDK/ELF.
struct Message{enum class ID{DisplayFrameSync};};
class MessageHandlerRegistration {public:MessageHandlerRegistration(Message::ID,std::function<void(Message*)>&& callback):callback_(std::move(callback)){}private:std::function<void(Message*)> callback_;};
