#pragma once

namespace hollow {

class Logger;

class SdlContext {
public:
    explicit SdlContext(Logger& logger);
    ~SdlContext();

    SdlContext(const SdlContext&) = delete;
    SdlContext& operator=(const SdlContext&) = delete;
    SdlContext(SdlContext&&) = delete;
    SdlContext& operator=(SdlContext&&) = delete;

private:
    Logger& logger_;
};

} // namespace hollow
