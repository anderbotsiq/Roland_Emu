/* scemu-test-default: what a new instance of the plugin starts from (the MACHINE page's "Salvar como padrão"), tried on
 * the plugin itself (clap.c, taken in whole for its requests) with a board image made here, nothing of Roland's.
 *
 * Usage: scemu-test-default FOLDER [ROMS]: FOLDER, empty, stands for the user's settings and board folders; with the
 * XV-3080's ROM set in ROMS the USER memory is tried too.  Exit 0 when all is well. */
#include "plugin/clap.c"
#include "../test-boards/synthetic.h"

static int failed, checked;

static void check(bool ok, const char *what)
{
	checked++;
	failed += !ok;
	printf("%s  %s\n", ok ? "ok    " : "FAILED", what);
	fflush(stdout);
}

static _Atomic bool called;
static void host_nothing(const clap_host_t *host) { }
static void host_callback(const clap_host_t *host) { atomic_store(&called, true); }
static const void *host_extension(const clap_host_t *host, const char *id) { return NULL; }
static const clap_host_t host = { CLAP_VERSION_INIT, NULL, "scemu-test-default", "", "", "1", host_extension, host_nothing, host_nothing, host_callback };

static const clap_plugin_t *made(void)
{
	const clap_plugin_t *p = factory_create(&factory, &host, ID_PREFIX "xv3080");
	if (!p || !p->init(p))
	{
		fprintf(stderr, "no instance\n");
		exit(2);
	}
	return p;
}

static instance_t *of(const clap_plugin_t *p) { return p->plugin_data; }

/* the board a new instance is given in the first SRX socket, "" none; the instance is gone after */
static const char *new_board(const char **origin)
{
	static char board[1024];
	const clap_plugin_t *p = made();
	snprintf(board, sizeof(board), "%s", of(p)->kept.board[4]);
	if (strcmp(board, of(p)->mc->profile.board[4]))
		snprintf(board, sizeof(board), "(the machine's is another)");
	if (origin)
		*origin = of(p)->origin;
	p->destroy(p);
	return board;
}

/* a request of the page's: whether it was done; its answer holds `has` */
static bool asked(const clap_plugin_t *p, const char *request, const char *has)
{
	char *got = op_machine(of(p), request);
	const bool ok = got && !strstr(got, "\"error\"") && (!has || strstr(got, has));
	if (!ok)
		printf("        %.*s -> %s\n", (int)strcspn(request, "\n"), request, got ? got : "(nothing)");
	free(got);
	return ok;
}

typedef struct
{
	uint8_t *data;
	size_t size, at;
} stream_t;

static int64_t stream_write(const clap_ostream_t *s, const void *data, uint64_t size)
{
	stream_t *to = s->ctx;
	to->data = realloc(to->data, to->size + size);
	memcpy(to->data + to->size, data, size);
	to->size += size;
	return (int64_t)size;
}

static int64_t stream_read(const clap_istream_t *s, void *data, uint64_t size)
{
	stream_t *from = s->ctx;
	const uint64_t n = size < from->size - from->at ? size : from->size - from->at;
	memcpy(data, from->data + from->at, n);
	from->at += n;
	return (int64_t)n;
}

static bool write_file(const char *path, const void *data, size_t size) { return scgui_write_file(path, data, size); }

static void running(const clap_plugin_t *p)
{
	p->activate(p, 44100, 32, 512);
	for (int n = 0; n < 1200 && !scmachine_ready(of(p)->mc); n++)
	{
		const struct timespec t = { 0, 100000000 };
		nanosleep(&t, NULL);
		if (atomic_exchange(&called, false))
			p->on_main_thread(p);
	}
}

/* the running machine on by so many seconds, what it sends taken into `got` */
static size_t render(instance_t *in, double seconds, uint8_t *got, size_t room)
{
	int32_t *outs[SCEMU_MAX_OUTPUTS] = { NULL };
	size_t n = 0;
	pthread_mutex_lock(&in->mc->lock);
	for (int k = 0; k < (int)(seconds * 100); k++)
	{
		scmachine_render(in->mc, outs, NULL, in->mc->rate / 100);
		n += scmachine_queue_take(&in->mc->from_machine[0], got + n, room - n);
	}
	pthread_mutex_unlock(&in->mc->lock);
	return n;
}

static void sysex(instance_t *in, const uint8_t *body, size_t n)
{
	uint8_t m[64] = { 0xf0, 0x41, 0x10, 0x00, 0x10 };
	unsigned sum = 0;
	memcpy(m + 5, body, n);
	for (size_t k = 1; k < n; k++)
		sum += body[k];
	m[5 + n] = (uint8_t)(-sum & 0x7f);
	m[6 + n] = 0xf7;
	pthread_mutex_lock(&in->mc->lock);
	scemu_midi_write(in->mc->m, 0, m, n + 7, 0);
	pthread_mutex_unlock(&in->mc->lock);
}

/* the name of USER patch 001 (20 00 00 00, twelve letters), asked of the instrument */
static const char *patch_name(instance_t *in)
{
	static char name[13];
	static const uint8_t ask_it[] = { 0x11, 0x20, 0, 0, 0, 0, 0, 0, 12 };
	uint8_t got[4096];
	memset(name, 0, sizeof(name));
	render(in, 1, got, sizeof(got));
	sysex(in, ask_it, sizeof(ask_it));
	const size_t n = render(in, 1, got, sizeof(got));
	for (size_t k = 0; k + 5 + 12 <= n; k++)
		if (got[k] == 0x12 && got[k + 1] == 0x20 && !got[k + 2] && !got[k + 3] && !got[k + 4])
			memcpy(name, got + k + 5, 12);
	return name;
}

static void user_memory(const char *conf, const char *nvram)
{
	static const char NAME[] = "Meu Patch 01";
	const clap_plugin_t *a = made();
	running(a);
	check(scmachine_ready(of(a)->mc), "the machine runs");
	printf("        USER patch 001 of a new instance: %s\n", patch_name(of(a)));
	uint8_t set[5 + 12] = { 0x12, 0x20 }, got[4096];
	memcpy(set + 5, NAME, 12);
	sysex(of(a), set, sizeof(set));
	render(of(a), 1, got, sizeof(got));
	check(!strcmp(patch_name(of(a)), NAME), "USER patch 001 written");
	check(asked(a, "default-save 1", NULL), "saved with the USER memory");
	check(asked(a, "default", "\"memory\":true"), "the page says so");
	a->destroy(a);
	const clap_plugin_t *b = made();
	running(b);
	check(!strcmp(patch_name(of(b)), NAME), "a new instance has the USER patch");
	b->destroy(b);
	/* another file in its place is not given to the machine, which still starts */
	write_file(nvram, "broken", 6);
	b = made();
	check(!of(b)->given_nvram, "a damaged memory file is left out");
	running(b);
	check(scmachine_ready(of(b)->mc), "and the machine runs without it");
	check(asked(b, "default-save 0", NULL) && !is_file(nvram) && is_file(conf), "saved without: the memory's file is gone");
	b->destroy(b);
}

int main(int argc, char **argv)
{
	if (argc < 2)
		return fprintf(stderr, "usage: %s FOLDER [ROMS]\n", argv[0]), 2;
	char env[1100], boards[1024], settings[4096], path[1100], other[1100], away[1100], conf[1100], nvram[1100], text[4096];
	const char *origin;
	snprintf(env, sizeof(env), "XDG_CONFIG_HOME=%s", argv[1]);
	putenv(env);
	snprintf(boards, sizeof(boards), "%s/boards", argv[1]);
	snprintf(path, sizeof(path), "%s/first.bin", boards);
	snprintf(other, sizeof(other), "%s/sub/another name.bin", boards);
	snprintf(away, sizeof(away), "%s/away.bin", argv[1]);
	snprintf(conf, sizeof(conf), "%s/scemu/plugin-default-xv3080.conf", argv[1]);
	snprintf(nvram, sizeof(nvram), "%s/scemu/plugin-default-xv3080.nvram", argv[1]);
	snprintf(settings, sizeof(settings), "boards = \"%s\"\nroms = \"%s\"\n%s%s%s", boards, argc > 2 ? argv[2] : boards,
	         argc > 2 ? "rom_xv3080 = \"" : "", argc > 2 ? argv[2] : "", argc > 2 ? "\"\n" : "");
	snprintf(text, sizeof(text), "%s/scemu/settings.conf", argv[1]);
	uint8_t *dump = board(5, 93, 4, 6, 0x1c0100);
	if (!write_file(text, settings, strlen(settings)) || !write_file(path, dump, WAVE_SRX_SIZE) || !entry_init(""))
		return fprintf(stderr, "cannot write in %s\n", argv[1]), 2;
	free(dump);

	check(!new_board(&origin)[0] && !strcmp(origin, "factory"), "a new instance starts without boards");

	/* a project of before, without boards */
	const clap_plugin_t *p = made();
	stream_t project = { 0 };
	const clap_ostream_t out = { &project, stream_write };
	check(state_save(p, &out), "a project saved without boards");
	check(asked(p, "default", "\"saved\":false"), "the page: the factory's default");
	snprintf(text, sizeof(text), "save\nmodel = xv3080\nboard = \"srx:E=%s\"\nfix_timer_relink = yes\n", path);
	check(asked(p, text, NULL), "a board put in on the page");
	check(asked(p, "default-save 0", NULL), "saved as the default");
	check(is_file(conf) && !is_file(nvram), "its file is there, no memory with it");
	check(asked(p, "default", "\"slot\":\"E\",\"missing\":false,\"name\":\"SRX-05: Supreme Dance\""), "the page: the default and its board");
	check(!asked(p, "default-save 1", NULL) && is_file(conf), "no USER memory to keep while nothing runs: refused, the default as it was");
	p->destroy(p);

	check(!strcmp(new_board(&origin), path) && !strcmp(origin, "default"), "a new instance has the board");

	/* the project's state stands in the default's place */
	p = made();
	const clap_istream_t in = { &project, stream_read };
	check(state_load(p, &in), "the project opened");
	check(!of(p)->kept.board[4][0] && !of(p)->mc->profile.board[4][0] && !strcmp(of(p)->origin, "project"), "it keeps no boards, as it was saved");
	p->destroy(p);
	free(project.data);

	/* the board's file renamed and in another folder, then nowhere, then back */
	uint8_t *data;
	size_t size;
	data = scemu_file_load(path, &size);
	write_file(other, data, size);
	remove(path);
	const char *now = new_board(NULL);
	check(strstr(now, "another name.bin") != NULL, "the board's file moved and renamed: found by what is in it");
	remove(other);
	check(!new_board(&origin)[0] && !strcmp(origin, "default"), "the board's file gone: the instance starts without it");
	p = made();
	check(asked(p, "default", "\"slot\":\"E\",\"missing\":true,\"name\":\"SRX-05: Supreme Dance\""), "the page says which is missing");
	p->destroy(p);
	write_file(path, data, size);
	check(!strcmp(new_board(NULL), path), "the file back: the board too");
	free(data);

	write_file(conf, "model = xv5080\n", 15);
	check(!new_board(&origin)[0] && !strcmp(origin, "factory"), "another model's file is left alone");
	write_file(conf, "\x01\x02 rubbish", 10);
	check(!new_board(&origin)[0] && !strcmp(origin, "factory"), "a damaged file is left alone");

	if (argc > 2)
		user_memory(conf, nvram);

	p = made();
	check(asked(p, "default-clear", NULL) && !is_file(conf) && !is_file(nvram), "back to the factory's: the files are gone");
	p->destroy(p);
	check(!new_board(&origin)[0] && !strcmp(origin, "factory"), "a new instance starts without boards again");
	entry_deinit();
	remove(path);
	printf("%d checks, %d failed\n", checked, failed);
	return failed ? 1 : 0;
}
