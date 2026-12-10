/* macOS plugins: the editor's files from Contents/Resources/editor.pak beside the binary, rather than built into each
 * of its architectures (bundle.cmake -DPAK=1, pak.sh): the file mapped once a process, and kept */
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct { const char *name; const unsigned char *data; size_t size; } editor_file_t;
extern const editor_file_t editor_bundle[];
extern const size_t editor_bundle_count;
extern const size_t editor_bundle_offset[];
extern const size_t editor_bundle_pak_size;

const unsigned char *editor_bundle_load(size_t n);

static pthread_once_t once = PTHREAD_ONCE_INIT;
static const unsigned char *pak;

/* the file mapped, where it is the size the table says */
static const unsigned char *map(const char *path)
{
	const int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return NULL;
	struct stat st;
	void *p = MAP_FAILED;
	if (!fstat(fd, &st) && (size_t)st.st_size == editor_bundle_pak_size && st.st_size > 0)
		p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
	close(fd);
	return p == MAP_FAILED ? NULL : p;
}

static void open_pak(void)
{
	Dl_info info;
	if (!dladdr((const void *)editor_bundle_load, &info) || !info.dli_fname)
		return;
	/* .../X.clap/Contents/MacOS/X: .../X.clap/Contents/Resources/editor.pak, else beside the binary */
	char path[4096];
	snprintf(path, sizeof path, "%s", info.dli_fname);
	char *slash = strrchr(path, '/');
	if (!slash)
		return;
	*slash = 0;
	char beside[4200], resources[4200];
	snprintf(beside, sizeof beside, "%s/editor.pak", path);
	slash = strrchr(path, '/');
	if (slash)
	{
		*slash = 0;
		snprintf(resources, sizeof resources, "%s/Resources/editor.pak", path);
		pak = map(resources);
	}
	if (!pak)
		pak = map(beside);
	if (!pak)
		fprintf(stderr, "scemu: the editor's files (editor.pak) are not in the bundle of %s\n", info.dli_fname);
}

const unsigned char *editor_bundle_load(size_t n)
{
	pthread_once(&once, open_pak);
	if (!pak || n >= editor_bundle_count)
		return NULL;
	return pak + editor_bundle_offset[n];
}
