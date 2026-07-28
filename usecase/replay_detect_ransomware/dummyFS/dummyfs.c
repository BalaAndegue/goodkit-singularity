#include "fcntl.h"
#define FUSE_USE_VERSION 30
#define MIN(a,b) (((a)<(b))?(a):(b))

#include <fuse.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/types.h>
#include <time.h>
#include <string.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <dirent.h>

unsigned long virtualfile_size = 0;

static int my_do_getattr( const char *path, struct stat *st )
{
  printf( "[getattr] Called\n" );
  printf( "\tAttributes of %s requested\n", path );

  st->st_uid = getuid(); // The owner of the file/directory is the user who mounted the filesystem
  st->st_gid = getgid(); // The group of the file/directory is the same as the group of the user who mounted the filesystem
  st->st_atime = time( NULL ); // The last "a"ccess of the file/directory is right now
  st->st_mtime = time( NULL ); // The last "m"odification of the file/directory is right now

  if (!strcmp("/", path)) {
    st->st_mode = S_IFDIR | 0755;
    st->st_nlink = 2; // Why "two" hardlinks instead of "one"? The answer is here: http://unix.stackexchange.com/a/101536
  }
  else {
    st->st_mode = S_IFREG | 0666;
    st->st_nlink = 1;
    st->st_size = virtualfile_size;
  }

  return 0;
}


static int my_do_readdir( const char *path, void *buffer, fuse_fill_dir_t filler, off_t offset, struct fuse_file_info *fi )
{
  filler( buffer, ".", NULL, 0 ); // Current Directory
  filler( buffer, "..", NULL, 0 ); // Parent Directory

  filler(buffer, "virtualfile", NULL, 0 );// Add a fake file

  return 0;
}


static int my_do_read( const char *path, char *buffer, size_t size, off_t offset, struct fuse_file_info *fi )
{
  printf( "[read] Called\n" );
  memset(buffer, 0, size);
  return size;
}

static int my_do_write( const char *path, const char *buffer, size_t size, off_t offset, struct fuse_file_info *fi )
{
  printf( "[write] Called\n" );
  return size;
}


static struct fuse_operations operations = {
  .getattr = my_do_getattr,
  .readdir = my_do_readdir,
  .read = my_do_read,
  .write = my_do_write,
};

int main( int argc, char *argv[] )
{
  if (argc < 3) {
    printf("usage: %s <size> <mounting point>", argv[0]);
    return(-1);
  }

  /* Get the size for the virtualfile from command line arguments */
  virtualfile_size = strtoul(argv[1], NULL, 10);
  printf("virtualfile_size = %lu", virtualfile_size);

  /* On lance le filesystem fuse */
  argv[1] = argv[0];
  return fuse_main( argc - 1, argv + 1, &operations, NULL );
}
