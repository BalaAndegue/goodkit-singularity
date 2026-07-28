/*
 * Copyright (C) 2012-2013 Citrix Inc
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published
 * by the Free Software Foundation; version 2.1 only. with the special
 * exception on linking described in file LICENSE.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 */

#define _GNU_SOURCE /* needed for O_DIRECT */

#include <sys/types.h>
#include <sys/stat.h>

#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <errno.h>

#include <caml/alloc.h>
#include <caml/memory.h>
#include <caml/signals.h>
#include <caml/fail.h>
#include <caml/callback.h>
#include <caml/bigarray.h>
#include <caml/unixsupport.h>

/* Custom openfile function to have O_DIRECT flag */
CAMLprim value stub_openfile_direct(value filename, value perm){
  CAMLparam2(filename, perm);
  CAMLlocal1(result);
  int fd;

  const char *filename_c = strdup(String_val(filename));

  caml_enter_blocking_section();
  int flags = 0;
#if defined(O_DIRECT)
  flags |= O_DIRECT;
#endif
  flags |= O_RDWR | O_SYNC | O_DSYNC | O_RSYNC;
  fd = open(filename_c, flags, Int_val(perm));
  caml_leave_blocking_section();

  free((void*)filename_c);

  if (fd == -1) uerror("open", filename);

  CAMLreturn(Val_int(fd));
}

/* Custom read function to have buffer correctly aligned */
CAMLprim value stub_read_direct(value fd, value buf, value ofs, value len)
{
  CAMLparam1(buf);
  long numbytes;
  int ret;

  /* O_DIRECT needs the read buffer to be aligned on 512B */
  char* iobuf = (char*) aligned_alloc(512, UNIX_BUFFER_SIZE);

  /* Reading size is rounded up to the nearest multiple of 512 */
  numbytes = ((Long_val(len) + 511) / 512) * 512;
  if (numbytes > UNIX_BUFFER_SIZE) numbytes = UNIX_BUFFER_SIZE;
  caml_enter_blocking_section();

  ret = read(Int_val(fd), iobuf, (int) numbytes);

  caml_leave_blocking_section();
  if (ret == -1) {

    /* Do not forget to free dynamic memory */
    free(iobuf);

    caml_uerror("read", Nothing);
  }
  memmove (&Byte(buf, Long_val(ofs)), iobuf, ret);

  /* Do not forget to free dynamic memory */
  free(iobuf);

  CAMLreturn(Val_int(ret));
}

/* Custom write function to have buffer correctly aligned */
CAMLprim value stub_write_direct(value fd, value buf, value vofs, value vlen)
{
  CAMLparam1(buf);
  long ofs, len, written;
  int buf_size, numbytes, ret;

  /* O_DIRECT needs the write buffer to be aligned on 512B */
  char* iobuf = (char*) aligned_alloc(512, UNIX_BUFFER_SIZE);

  ofs = Long_val(vofs);
  len = Long_val(vlen);
  written = 0;
  while (len > 0) {
    buf_size = len > UNIX_BUFFER_SIZE ? UNIX_BUFFER_SIZE : len;

    /* Writing size is rounded up to the nearest multiple of 512 */
    numbytes = ((len + 511) / 512) * 512;
    numbytes = numbytes > UNIX_BUFFER_SIZE ? UNIX_BUFFER_SIZE : numbytes;
    memmove (iobuf, &Byte(buf, ofs), buf_size);

    /* Add 0 padding before writing */
    memset(iobuf + buf_size, 0, numbytes - buf_size);

    caml_enter_blocking_section();
    ret = write(Int_val(fd), iobuf, numbytes);
    caml_leave_blocking_section();
    if (ret == -1) {
      if ((errno == EAGAIN || errno == EWOULDBLOCK) && written > 0) break;

      /* Do not forget to free dynamic memory */
      free(iobuf);

      caml_uerror("write", Nothing);
    }
    written += ret;
    ofs += ret;
    len -= ret;
  }

  /* Do not forget to free dynamic memory */
  free(iobuf);

  CAMLreturn(Val_long(written));
}
