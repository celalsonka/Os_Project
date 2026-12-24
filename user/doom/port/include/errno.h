/* errno.h — The error number of the last failed call. */
#ifndef ERRNO_H
#define ERRNO_H

extern int errno;

#define ENOENT 2                /* No such file (numbers as on Linux) */
#define EISDIR 21               /* Is a directory */

#endif
