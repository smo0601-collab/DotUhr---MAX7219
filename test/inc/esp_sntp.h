#pragma once
extern void(*simNtp)(struct timeval*);
inline void sntp_set_time_sync_notification_cb(void(*f)(struct timeval*)){simNtp=f;}
inline void configTzTime(const char*tz,const char*,const char*,const char*){setenv("TZ",tz,1);tzset();}
