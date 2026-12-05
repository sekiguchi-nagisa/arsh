/*
 * Copyright (C) 2018 Nagisa Sekiguchi
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef MISC_LIB_LOGGER_BASE_HPP
#define MISC_LIB_LOGGER_BASE_HPP

#include <atomic>
#include <cstdarg>
#include <cstring>
#include <string>

#include "fatal.h"
#include "files.hpp"
#include "resource.hpp"
#include "time_util.hpp"

BEGIN_MISC_LIB_NAMESPACE_DECL

// not change decl order
enum class LogLevel : unsigned char { DEBUG, INFO, WARNING, ERROR, FATAL, NONE };

inline const char *toString(LogLevel level) {
  constexpr const char *str[] = {"debug", "info", "warning", "error", "fatal", "none"};
  return str[static_cast<unsigned int>(level)];
}

namespace detail_logger {

template <bool T>
class LoggerBase {
protected:
  static_assert(T, "not allowed instantiation");

  std::atomic<LogLevel> severity{LogLevel::FATAL};
  const FilePtr filePtr;

  /**
   * load logger setting from env
   * @param prefix
   * if empty, set LogLevel::NONE
   * @param fallback
   * if env not defined
   */
  explicit LoggerBase(const char *prefix, const LogLevel fallback = LogLevel::FATAL)
      : severity(getSeverityFromEnv(prefix, fallback)), filePtr(createAppenderFromEnv(prefix)) {}

  LoggerBase(LogLevel level, FilePtr &&file) : severity(level), filePtr(std::move(file)) {}

  ~LoggerBase() = default;

  /**
   * thread safe logging api
   * @param level
   * @param fmt
   * @param list
   */
  void log(LogLevel level, const char *fmt, va_list list) const;

public:
  void operator()(LogLevel level, const char *fmt, ...) const
      __attribute__((format(printf, 3, 4))) {
    va_list arg;
    va_start(arg, fmt);
    this->log(level, fmt, arg);
    va_end(arg);
  }

  bool enabled(const LogLevel level) const {
    return this->filePtr && toUnderlying(level) < toUnderlying(LogLevel::NONE) &&
           toUnderlying(level) >= toUnderlying(this->getSeverity());
  }

  void setSeverity(LogLevel level) { this->severity.store(level, std::memory_order_relaxed); }

  LogLevel getSeverity() const { return this->severity.load(std::memory_order_relaxed); }

  const FilePtr &getAppender() const { return this->filePtr; }

private:
  /**
   *
   * @param envPrefix
   * if null or empty, return NONE
   * @param fallback
   * if env is not defined
   * @return
   */
  static LogLevel getSeverityFromEnv(const char *envPrefix, LogLevel fallback);

  static FilePtr createAppenderFromEnv(const char *envPrefix);
};

template <bool T>
void LoggerBase<T>::log(LogLevel level, const char *fmt, va_list list) const {
  if (!this->enabled(level)) {
    return;
  }

  // create body
  char *str = nullptr;
  if (vasprintf(&str, fmt, list) == -1) {
    fatal_perror("");
  }

  // create header
  char header[128];
  header[0] = '\0';

  const auto now = timestampToTimespec(getCurrentTimestamp());
  struct tm local{};
  if (localtime_r(&now.tv_sec, &local)) {
    char buf[32];
    strftime(buf, std::size(buf), "%F %T", &local);
    snprintf(header, std::size(header), "%s.%06d <%s> [%d] ", buf,
             static_cast<unsigned int>(now.tv_nsec) / 1000, toString(level), getpid());
  }

  // print body
  fprintf(this->filePtr.get(), "%s%s\n", header, str);
  free(str);

  if (level == LogLevel::FATAL) {
    fflush(this->filePtr.get());
    abort();
  }
}

template <bool T>
LogLevel LoggerBase<T>::getSeverityFromEnv(const char *envPrefix, const LogLevel fallback) {
  if (!envPrefix || !*envPrefix) {
    return LogLevel::NONE;
  }
  std::string key = envPrefix;
  key += "_LEVEL";
  if (const char *level = getenv(key.c_str())) {
    for (auto i = static_cast<unsigned int>(LogLevel::DEBUG);
         i < static_cast<unsigned int>(LogLevel::NONE) + 1; i++) {
      auto s = static_cast<LogLevel>(i);
      if (strcasecmp(toString(s), level) == 0) {
        return s;
      }
    }
  }
  return fallback;
}

template <bool T>
FilePtr LoggerBase<T>::createAppenderFromEnv(const char *envPrefix) {
  if (envPrefix && *envPrefix) {
    std::string key = envPrefix;
    key += "_APPENDER";
    FilePtr file;
    if (const char *appender = getenv(key.c_str()); appender && *appender) {
      file = createFilePtr(fopen, appender, "we");
    }
    if (!file) {
      file = createFilePtr(fdopen, dupFDCloseOnExec(STDERR_FILENO), "w");
    }
    return file;
  }
  return nullptr;
}

} // namespace detail_logger

using LoggerBase = detail_logger::LoggerBase<true>;

struct NullLogger : public LoggerBase {
  NullLogger() : LoggerBase(LogLevel::NONE, nullptr) {}
};

template <typename T>
class SingletonLogger : public LoggerBase, public Singleton<T> {
protected:
  explicit SingletonLogger(const char *prefix) : LoggerBase(prefix) {}

public:
  static void Info(const char *fmt, ...) __attribute__((format(printf, 1, 2))) {
    va_list arg;
    va_start(arg, fmt);
    Singleton<T>::instance().log(LogLevel::INFO, fmt, arg);
    va_end(arg);
  }

  static void Warning(const char *fmt, ...) __attribute__((format(printf, 1, 2))) {
    va_list arg;
    va_start(arg, fmt);
    Singleton<T>::instance().log(LogLevel::WARNING, fmt, arg);
    va_end(arg);
  }

  static void Error(const char *fmt, ...) __attribute__((format(printf, 1, 2))) {
    va_list arg;
    va_start(arg, fmt);
    Singleton<T>::instance().log(LogLevel::ERROR, fmt, arg);
    va_end(arg);
  }

  static void Fatal(const char *fmt, ...) __attribute__((format(printf, 1, 2))) {
    va_list arg;
    va_start(arg, fmt);
    Singleton<T>::instance().log(LogLevel::FATAL, fmt, arg);
    va_end(arg);
  }

  static bool Enabled(LogLevel level) { return Singleton<T>::instance().enabled(level); }
};

#define LOG_(logger, L, ...)                                                                       \
  do {                                                                                             \
    if (auto &_logger = (logger); _logger.enabled(L)) {                                            \
      _logger(L, __VA_ARGS__);                                                                     \
    }                                                                                              \
  } while (false)

END_MISC_LIB_NAMESPACE_DECL

#endif // MISC_LIB_LOGGER_BASE_HPP
