// What happens on a console nobody can attach a debugger to: ux0:data/ourtaiko/log.txt, and the last run's
// beside it as log_old.txt. Lines are written by a thread of their own; the caller never waits for the card.
#ifndef OTPV_LOG_VITA_H
#define OTPV_LOG_VITA_H

#ifdef __vita__
#ifdef __cplusplus
extern "C" {
#endif
void log_open(const char* dir);
void log_line(const char* format, ...) __attribute__((format(printf, 1, 2)));
#ifdef __cplusplus
}
#endif
#else
#define log_line(...) ((void)0)
#endif

#endif  // OTPV_LOG_VITA_H
