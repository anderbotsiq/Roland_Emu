/* SPDX-License-Identifier: BSD-3-Clause */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plugin/lv2/profile.h"

uint8_t *xv_file_read(const char *path, size_t *size)
{
	*size = 0;
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	uint8_t *data = NULL;
	if (fseek(f, 0, SEEK_END) == 0)
	{
		const long n = ftell(f);
		rewind(f);
		data = n > 0 ? malloc((size_t)n + 1) : NULL;
		if (data && fread(data, 1, (size_t)n, f) == (size_t)n)
		{
			data[n] = 0;
			*size = (size_t)n;
		}
		else
		{
			free(data);
			data = NULL;
		}
	}
	fclose(f);
	return data;
}

void xv_nvram_path(const char *dir, char *out, size_t size)
{
	snprintf(out, size, "%s/" XV_MODEL "/nvram.bin", dir);
}

bool xv_profile(const char *dir, scgui_profile_t *p, bool *two_cores, char *err, size_t err_size)
{
	char path[600], ini[600];
	snprintf(path, sizeof(path), "%s/" XV_MODEL ".conf", dir);
	snprintf(ini, sizeof(ini), "%s/config.ini", dir);
	err[0] = 0;
	*two_cores = true;
	size_t size;
	char *given = (char *)xv_file_read(ini, &size);
	char *text = malloc(size + 64);
	if (text)
	{
		size_t n = (size_t)sprintf(text, "model = " XV_MODEL "\nfix_timer_relink = yes\n");
		for (char *line = given; line && *line; )
		{
			char *end = line + strcspn(line, "\r\n"), *next = *end ? end + 1 : end;
			*end = 0;
			const char *key = line + strspn(line, " \t");
			int cores;
			if (sscanf(key, "cores = %d", &cores) == 1)
				*two_cores = cores > 1;
			else if (*key != '[' && strncmp(key, "model", 5))
				n += (size_t)sprintf(text + n, "%s\n", line);
			line = next;
		}
		scgui_profile_parse(p, path, text, err, err_size);
	}
	free(text);
	free(given);
	if (!p->rom[0] && !p->roms[0])
		snprintf(p->rom, sizeof(p->rom), "%s/" XV_MODEL, dir);
	return !err[0];
}
