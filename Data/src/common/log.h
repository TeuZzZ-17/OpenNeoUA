// Logging: game, graphics and network log files (Data/env) mirrored to crash diagnostics.
#ifndef LOG_H_INCLUDED
#define LOG_H_INCLUDED

#include <string>

void ypa_log__ypa_general_log();
void ypa_log_out(const char *format, ...);
void yw_SetLogFilesEnabled(bool enabled);
void yw_SetLogFolder(const std::string &folder); // instead of env; it has to exist

void init_d3dlog();
void log_d3dlog(const char *format, ...);

void log_netlog(const char *format, ...);

#endif // LOG_H_INCLUDED
