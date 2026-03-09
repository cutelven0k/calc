#pragma once
#ifndef CALC_SCOPED_FD_H
#define CALC_SCOPED_FD_H

#include <unistd.h>

namespace calc {

class ScopedFd final {
public:
    explicit ScopedFd(int fd = -1) noexcept
        : fd_(fd)
    {
    }

    ~ScopedFd()
    {
        reset();
    }

    ScopedFd(const ScopedFd&) = delete;
    ScopedFd& operator=(const ScopedFd&) = delete;

    ScopedFd(ScopedFd&& other) noexcept
        : fd_(other.release())
    {
    }

    ScopedFd& operator=(ScopedFd&& other) noexcept
    {
        if (this != &other) {
            reset(other.release());
        }
        return *this;
    }

    bool valid() const noexcept
    {
        return fd_ >= 0;
    }

    int get() const noexcept
    {
        return fd_;
    }

    int release() noexcept
    {
        const int value = fd_;
        fd_ = -1;
        return value;
    }

    void reset(int next_fd = -1) noexcept
    {
        if (fd_ >= 0) {
            (void)::close(fd_);
        }
        fd_ = next_fd;
    }

private:
    int fd_ = -1;
};

} // namespace calc

#endif // CALC_SCOPED_FD_H
