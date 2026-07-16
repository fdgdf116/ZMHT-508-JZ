#ifndef __LOGGER_H_
#define __LOGGER_H_

#include <assert.h>
#include <stdio.h>

int StripSlash(const char * path,char *buffer);
unsigned long diff_timespec(struct timespec *end_tm, struct timespec *start_tm);

#define ERROR(f,fmt, ...) \
        do { fprintf(stderr, "ERROR:%s:%d: " fmt "\n", __func__, __LINE__, ##__VA_ARGS__); } while (0)

#define LOG_FATAL(f,fmt, ...) \
    {do { char tmp_[256] = {0};StripSlash(__FILE__,tmp_); fprintf(stderr, "ASSERT: %s: %s [L:%d]: " fmt "\n",tmp_, __func__, __LINE__, ##__VA_ARGS__);} while (0);assert(0);}

#define LOG_ERROR(f,fmt, ...) \
    do { char tmp_[256] = {0};StripSlash(__FILE__,tmp_); printf("ERROR: %s: %s [L:%d]: " fmt "\n",tmp_, __func__, __LINE__, ##__VA_ARGS__); } while (0);

#define LOG_WARN(f,fmt, ...) \
    do { char tmp_[256] = {0};StripSlash(__FILE__,tmp_); printf("WARN: %s: %s [L:%d]: " fmt "\n",tmp_,__func__, __LINE__, ##__VA_ARGS__); } while (0);

#define log(fmt, ...) \
    do { char tmp_[256] = {0};StripSlash(__FILE__,tmp_); printf("WARN: %s: %s [L:%d]: " fmt "\n",tmp_,__func__, __LINE__, ##__VA_ARGS__); } while (0);

#ifdef DEBUG
#define LOG_DEBUG(f,fmt, ...) \
    do { char tmp_[256] = {0};StripSlash(__FILE__,tmp_); printf("DEBUG: %s:%s [L:%d]: " fmt "\n", tmp_,__func__, __LINE__, ##__VA_ARGS__); } while (0);
#define error(fmt, ...) \
    do { char tmp_[256] = {0};StripSlash(__FILE__,tmp_); printf("WARN: %s: %s [L:%d]: " fmt "\n",tmp_,__func__, __LINE__, ##__VA_ARGS__); } while (0);
#else
#define LOG_DEBUG(f,fmt, ...) {}
#define error(fmt, ...) {}
#endif

#endif /* __LOGGER_H_ */