/* Small library to communicate with the virtio_blk probe driver from the
 * libgoodkit project. This probe was implemented in Firecracker and save
 * a copy of all virtio_blk_req struct exchanged between the Target VM
 * and the hypervisor
 *
 * Author: Téo PISENTI
 */

#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

#include <caml/alloc.h>
#include <caml/memory.h>
#include <caml/signals.h>
#include <caml/fail.h>
#include <caml/callback.h>
#include <caml/bigarray.h>
#include <caml/unixsupport.h>

#define BUFLEN 10000

/** Response from the libgoodkit blk_probe */
struct __attribute__((packed)) virtio_blk_probe_response {
  uint32_t type;
  uint64_t sector;
  uint32_t size;
  uint32_t disk_id;
};

/** Get the next virtio_blk_probe_response struct from the Firecracker buffer of
 * intercepted requests
 * @param fd a read/write file descriptor to /dev/obs_transporter
 * @return Some(virtio_blk_probe_response) if the operation succeed, None if the
 * buffer is empty or there was an error
 */
CAMLprim value stub_read_virtio_blk_probe(value fd)
{
  CAMLparam0();
  CAMLlocal2(virtio_blk_resp, virtio_blk_resp_opt);
  int ret;
  struct virtio_blk_probe_response buf;

  caml_enter_blocking_section();

  ret = ioctl(Int_val(fd), 0x800468c9, &buf);

  caml_leave_blocking_section();
  if (ret == -1) {
    /* there was an error */
    caml_uerror("ioctl", Nothing);
  }
  else if (ret == 0) {
    /* the ioctl returns 0 if it worked */
    virtio_blk_resp = caml_alloc(4, 0);
    Store_field(virtio_blk_resp, 0, Val_int(buf.type));
    Store_field(virtio_blk_resp, 1, caml_copy_int64(buf.sector));
    Store_field(virtio_blk_resp, 2, Val_int(buf.size));
    Store_field(virtio_blk_resp, 3, Val_int(buf.disk_id));
    virtio_blk_resp_opt = caml_alloc_some(virtio_blk_resp);
    CAMLreturn(virtio_blk_resp_opt);
  }
  else {
    /* the queue in the hypervisor is empty or there was an unknown error */
    CAMLreturn(Val_none);
  }
}

/** Force sending of events not yet sent by blk_probe to the stream
 * @param fd a read/write file descriptor to /dev/obs_transporter
 */
CAMLprim value stub_flush_virtio_blk_stream(value fd)
{
  CAMLparam0();
  int ret;

  caml_enter_blocking_section();

  ret = ioctl(Int_val(fd), 0x68c8, NULL);

  caml_leave_blocking_section();
  if (ret == -1) {
    /* there was an error */
    caml_uerror("ioctl", Nothing);
  }

  CAMLreturn(Val_unit);
}

/** Read all available data from the stream and return as a list of
 * virtio_blk_probe_response. WARNING: THE LIST IS IN REVERSE ORDER
 * @param fd a read O_NONBLOCK file descriptor to /dev/blk_probe
 * @return the reversed list of last available blk events
 */
CAMLprim value stub_read_virtio_blk_stream(value fd)
{
  CAMLparam0();
  CAMLlocal3(virtio_blk_resp, virtio_blk_resp_list, cons_el);
  int n; /* n is in BYTES !!! */
  struct virtio_blk_probe_response buf[BUFLEN];

  /* begin with the empty list */
  virtio_blk_resp_list = Val_emptylist;

  /* read all available data from the blk_probe stream */
  while ((n = read(Int_val(fd), buf, sizeof(buf))) > 0) {

    if (n % sizeof(buf[0]) != 0) {
      /* there is one of the read structs which is incomplete */
      caml_failwith("corrupted stream");
    }

    for (int i = 0; i < (n / sizeof(buf[0])); i++) {
      /* alloc a new element of the list */
      virtio_blk_resp = caml_alloc(4, 0);
      Store_field(virtio_blk_resp, 0, Val_int(buf[i].type));
      Store_field(virtio_blk_resp, 1, caml_copy_int64(buf[i].sector));
      Store_field(virtio_blk_resp, 2, Val_int(buf[i].size));
      Store_field(virtio_blk_resp, 3, Val_int(buf[i].disk_id));

      /* add to the head of the list */
      cons_el = caml_alloc(2, 0);               /* Allocate a cons cell */
      Store_field(cons_el, 0, virtio_blk_resp); /* car = the current struct */
      Store_field(cons_el, 1,
                  virtio_blk_resp_list); /* cdr = the previous list */
      virtio_blk_resp_list = cons_el; /* point list to new head */
    }
  }

  if (n < 0 && errno != EWOULDBLOCK) {
    /* there was an error */
    caml_uerror("read", Nothing);
  }

  /* return the list */
  CAMLreturn(virtio_blk_resp_list);
}
