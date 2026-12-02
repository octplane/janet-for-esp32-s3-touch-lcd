/* POSIX calls Janet links against that ESP-IDF's newlib does not provide. */
#include <errno.h>

/* Only used by io_file_marshal (passing files between threads), which we never do */
int dup(int fd)
{
    (void)fd;
    errno = ENOSYS;
    return -1;
}
