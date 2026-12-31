/* Minimal newlib system-call stubs for the bare-metal STM32G491 build.
 * The firmware does not use stdio or a file system, so these only keep
 * libc's linker references satisfied; _sbrk backs malloc if it is called.
 */
#include <errno.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/types.h>

extern char end;
extern char _estack;

void *_sbrk(ptrdiff_t incr)
{
  static char *heap_end;
  char *previous;

  if (heap_end == 0)
  {
    heap_end = &end;
  }
  previous = heap_end;
  if ((incr > 0) &&
      ((uintptr_t)heap_end + (uintptr_t)incr >
       (uintptr_t)&_estack - 0x2000U))
  {
    errno = ENOMEM;
    return (void *)-1;
  }
  heap_end += incr;
  return previous;
}

int _write(int file, char *ptr, int len)
{
  (void)file;
  (void)ptr;
  (void)len;
  errno = ENOSYS;
  return -1;
}

int _read(int file, char *ptr, int len)
{
  (void)file;
  (void)ptr;
  (void)len;
  errno = ENOSYS;
  return -1;
}

int _close(int file)
{
  (void)file;
  return -1;
}

int _lseek(int file, int ptr, int dir)
{
  (void)file;
  (void)ptr;
  (void)dir;
  return 0;
}

int _fstat(int file, struct stat *st)
{
  (void)file;
  if (st != 0)
  {
    st->st_mode = S_IFCHR;
  }
  return 0;
}

int _isatty(int file)
{
  (void)file;
  return 1;
}

int _kill(int pid, int sig)
{
  (void)pid;
  (void)sig;
  errno = EINVAL;
  return -1;
}

int _getpid(void)
{
  return 1;
}

void _exit(int status)
{
  (void)status;
  while (1)
  {
  }
}