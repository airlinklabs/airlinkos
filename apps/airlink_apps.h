/* Airlink OS - entry points of the built-in desktop programs (linked into the kernel image) */
#ifndef AIRLINK_APPS_H
#define AIRLINK_APPS_H

/* display manager: splash + login; calls session_run() after a successful login. Never returns
   (it loops back to the login screen after logout, or powers off / reboots on request). */
void desktop_start(void);

/* desktop session: runs until the user logs out, reboots or powers off. */
void session_run(const char *user, int uid, int gid, const char *home);

/* request a power action from the desktop (handled by the kernel) */
void power_request(const char *what); /* "logout" | "reboot" | "poweroff" */
int  power_take_request(char *out, int n);

#endif
