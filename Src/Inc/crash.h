#ifndef _CRASH_H_
#define _CRASH_H
#include <stdio.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /// Fatal error: shows the text and halts. Use only for programming errors.
    void CRASH(const char *txt);

    /// Non-fatal error: popup with the title, the text ('\n' separates lines)
    /// and an OK button. Waits for OK, restores the screen and returns, so the
    /// caller cancels the failed operation and the window keeps working.
    void WARNING(const char *title, const char *text);

    /// Question popup with YES and NO (highlighted). Restores the screen, returns 1 for YES.
    int WARNING_ASK(const char *title, const char *text);

    /// Error that makes the current window unusable: full screen message with
    /// a Home button. Returns when Home is tapped; the caller must then return
    /// to the main menu (the main menu redraws itself).
    void WARNING_HOME(const char *title, const char *text);

#ifdef __cplusplus
}
#endif

#define CRASHF(fmt, ...)                  \
    do                                    \
    {                                     \
        char __str[256];                  \
        sprintf(__str, fmt, __VA_ARGS__); \
        CRASH(__str);                     \
    } while ((void)0, 0)

#define WARNINGF(title, fmt, ...)                         \
    do                                                    \
    {                                                     \
        char __str[160];                                  \
        snprintf(__str, sizeof __str, fmt, __VA_ARGS__);  \
        WARNING(title, __str);                            \
    } while ((void)0, 0)
#endif
