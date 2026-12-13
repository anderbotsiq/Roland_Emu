/* The window's drawing for a machine without a GPU: only what changed since the last frame.
 *
 * The window library draws each frame whole, which a GPU does not feel; Mesa on the Zynthian's processor takes half a
 * second over it.  Here its renderer is stepped in front of by the linker (--wrap, CMakeLists.txt), in this plugin's
 * window alone: each frame's drawing commands are compared with the last one's, the boxes of those that came or went
 * gathered into a few rectangles, and the renderer called once for each, its output cut to it.  The picture is kept in a
 * framebuffer of its own, and of it those rectangles alone go to the window, in place of the swap of its buffers: the
 * device's memory is shared with the sound, which every copy of the whole window was heard to disturb.  What another
 * window covers the X server keeps (its backing store); where it says it has lost some, the picture goes there whole.
 *
 * SPDX-License-Identifier: BSD-3-Clause */
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <unordered_map>
#include <vector>
#include "instance.h"
#include "gl/api.h"
#include "quickdom/quickdom_gl.h"
#include <GL/glx.h>
#include <X11/Xutil.h>

namespace op = qdom::op;

extern "C"
{
qdom_gl_t *__real_qdom_gl_create(qdom_t *dom);
void __real_qdom_gl_destroy(qdom_gl_t *gl);
void __real_qdom_gl_draw(qdom_gl_t *gl, const qdom_commands_t *commands, double width, double height, double scale);
void __real_glDisable(GLenum what);
void __real_glXSwapBuffers(Display *display, GLXDrawable window);
int __real_XNextEvent(Display *display, XEvent *event);
}

namespace
{

constexpr size_t RECTS = 6;           // the most the renderer is called for in a frame
constexpr float WORTH = 20000;        // pixels: two rectangles this near in area to the one around both are one
constexpr float EDGE = 2;             // pixels around a box: its smooth edge, and its place on whole ones

struct Box
{
	float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;

	bool empty() const { return x0 >= x1 || y0 >= y1; }
	float area() const { return empty() ? 0 : (x1 - x0) * (y1 - y0); }
	void point(float x, float y)
	{
		x0 = std::min(x0, x);
		y0 = std::min(y0, y);
		x1 = std::max(x1, x);
		y1 = std::max(y1, y);
	}
	void cut(const Box &b)
	{
		x0 = std::max(x0, b.x0);
		y0 = std::max(y0, b.y0);
		x1 = std::min(x1, b.x1);
		y1 = std::min(y1, b.y1);
	}
	void grow(float by)
	{
		x0 -= by;
		y0 -= by;
		x1 += by;
		y1 += by;
	}
	bool meets(const Box &b) const { return x0 < b.x1 && b.x0 < x1 && y0 < b.y1 && b.y0 < y1; }
	Box with(const Box &b) const
	{
		return { std::min(x0, b.x0), std::min(y0, b.y0), std::max(x1, b.x1), std::max(y1, b.y1) };
	}
};

/* one drawing command: all that it is drawn from, in a number, and where it falls */
struct Item
{
	uint64_t what;
	Box box;
};

struct State
{
	float m[6] = { 1, 0, 0, 1, 0, 0 };
	float alpha = 1;
	bool clipped = false;
	Box clip;

	void map(Box &b, float x, float y) const { b.point(m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]); }
	Box rect(float x, float y, float w, float h) const
	{
		Box b;
		map(b, x, y);
		map(b, x + w, y);
		map(b, x, y + h);
		map(b, x + w, y + h);
		return b;
	}
};

uint64_t mix(uint64_t h, const void *data, size_t size)
{
	const auto *p = static_cast<const uint8_t *>(data);
	for (; size >= 4; p += 4, size -= 4)
	{
		uint32_t v;
		std::memcpy(&v, p, 4);
		h = (h ^ v) * 0x9e3779b97f4a7c15ull;
		h ^= h >> 29;
	}
	for (; size; p++, size--)
		h = (h ^ *p) * 0x100000001b3ull;
	return h;
}

int length_of(int o)
{
	switch (o)
	{
	case op::SAVE: case op::RESTORE: case op::BEGIN: case op::CLOSE: return 0;
	case op::ALPHA: return 1;
	case op::MOVE: case op::LINE: return 2;
	case op::CLIP: case op::FILL: case op::CLEAR: return 4;
	case op::BEZIER: case op::IMAGE: case op::TRANSFORM: return 6;
	case op::STROKE: return 7;
	case op::TEXT: case op::SHADOW: return 10;
	case op::RECT: return 12;
	case op::STROKE_RECT: return 13;
	case op::GRADIENT: return 25;
	default: return -1;
	}
}

bool draws(int o)
{
	return o == op::RECT || o == op::STROKE_RECT || o == op::TEXT || o == op::FILL || o == op::STROKE || o == op::IMAGE
	       || o == op::SHADOW || o == op::GRADIENT;
}

struct Damage
{
	qdom_gl_t *gl = nullptr;
	void (*taker)(void *, int, int, int, const unsigned char *) = nullptr;   // the renderer's own of pictures
	std::unordered_map<int, uint32_t> pictures;   // each picture's version
	uint32_t picture = 0;
	GLuint fbo = 0, color = 0, stencil = 0;
	int width = 0, height = 0;
	double scale = 0;
	std::vector<Item> last, now;
	std::vector<float> part;
	struct Pixels { int x, y, w, h; };
	std::vector<Pixels> fresh;         // drawn and not yet in the window, from its top left
	bool drawn = false;
	bool lost = false;                 // the window's picture, or a part of it
	std::vector<uint32_t> row, copy;
	Display *display = nullptr;
	Window window = 0;
	GC gc = nullptr;
	XWindowAttributes about;
	bool whole = true;
} d;

bool cutting;                          // the renderer is not to lift the scissor

void take_picture(void *ctx, int id, int width, int height, const unsigned char *rgba)
{
	(void)ctx;
	d.pictures[id] = ++d.picture;
	if (d.taker)
		d.taker(d.gl, id, width, height, rgba);
}

/* The commands read as the renderer reads them.  False for one not known: the frame is drawn whole. */
bool items_of(const qdom_commands_t &c, std::vector<Item> &out)
{
	out.clear();
	std::vector<std::string_view> texts;
	for (size_t i = 0, from = 0; i < c.texts_size; i++)
		if (!c.texts[i])
		{
			texts.emplace_back(c.texts + from, i - from);
			from = i + 1;
		}
		else if (i + 1 == c.texts_size)
			texts.emplace_back(c.texts + from, i + 1 - from);
	std::vector<State> stack(1);
	uint64_t path = 0;
	Box shape;
	for (size_t i = 0; i < c.count; )
	{
		const int o = int(c.data[i++]);
		const int n = length_of(o);
		if (n < 0 || i + size_t(n) > c.count)
			return false;
		const float *a = c.data + i;
		i += size_t(n);
		State &s = stack.back();
		Box b;
		float spread = 0;
		switch (o)
		{
		case op::SAVE: stack.push_back(State(s)); continue;
		case op::RESTORE:
			if (stack.size() > 1)
				stack.pop_back();
			continue;
		case op::CLIP:
		{
			const Box r = s.rect(a[0], a[1], a[2], a[3]);
			if (s.clipped)
				s.clip.cut(r);
			else
				s.clip = r;
			s.clipped = true;
			continue;
		}
		case op::ALPHA: s.alpha *= a[0]; continue;
		case op::TRANSFORM:
		{
			const float m[6] = { s.m[0] * a[0] + s.m[2] * a[1], s.m[1] * a[0] + s.m[3] * a[1], s.m[0] * a[2] + s.m[2] * a[3],
			                     s.m[1] * a[2] + s.m[3] * a[3], s.m[0] * a[4] + s.m[2] * a[5] + s.m[4],
			                     s.m[1] * a[4] + s.m[3] * a[5] + s.m[5] };
			std::memcpy(s.m, m, sizeof(m));
			continue;
		}
		case op::CLEAR: continue;
		case op::BEGIN:
			path = 1;
			shape = Box();
			continue;
		case op::MOVE: case op::LINE: case op::BEZIER: case op::CLOSE:
			path = mix(path, &o, sizeof(o));
			path = mix(path, a, size_t(n) * sizeof(float));
			path = mix(path, s.m, sizeof(s.m));
			for (int k = 0; k + 1 < n; k += 2)
				s.map(shape, a[k], a[k + 1]);
			continue;
		case op::FILL: b = shape; break;
		case op::STROKE:
			b = shape;
			// a sharp corner's point goes ten half widths out
			spread = a[0] * (int(a[2]) == 0 ? 5 : 1);
			break;
		case op::RECT: b = s.rect(a[0], a[1], a[2], a[3]); break;
		case op::STROKE_RECT:
			b = s.rect(a[0], a[1], a[2], a[3]);
			spread = a[8];
			break;
		case op::IMAGE: b = s.rect(a[1], a[2], a[3], a[4]); break;
		case op::SHADOW:
			b = s.rect(a[0], a[1], a[2], a[3]);
			spread = a[5];
			break;
		case op::GRADIENT: b = s.rect(a[0], a[1], a[2], a[3]); break;
		case op::TEXT:
		{
			// no glyph is wider than its size and a half, nor a byte more than a glyph
			const size_t t = size_t(a[9]);
			const float bytes = t < texts.size() ? float(texts[t].size()) : 0, size = a[3];
			b = s.rect(a[0] - size, a[1] - size * 1.5f, bytes * (size * 1.5f + std::max(0.0f, a[4])) + 2 * size, size * 2.5f);
			break;
		}
		default: return false;
		}
		uint64_t h = mix(uint64_t(o) + 1, a, size_t(o == op::TEXT ? n - 1 : n) * sizeof(float));
		h = mix(h, &s.alpha, sizeof(s.alpha));
		if (o == op::FILL || o == op::STROKE)
			h = mix(h, &path, sizeof(path));
		else
			h = mix(h, s.m, sizeof(s.m));
		if (o == op::TEXT && size_t(a[9]) < texts.size())
			h = mix(h, texts[size_t(a[9])].data(), texts[size_t(a[9])].size());
		if (o == op::IMAGE)
		{
			const uint32_t version = d.pictures[int(a[0])];
			h = mix(h, &version, sizeof(version));
		}
		if (s.clipped)
			h = mix(h, &s.clip, sizeof(s.clip));
		b.grow(spread * std::max(1.0f, std::sqrt(std::fabs(s.m[0] * s.m[3] - s.m[1] * s.m[2]))) + EDGE);
		if (s.clipped)
		{
			Box clip = s.clip;
			clip.grow(EDGE);
			b.cut(clip);
		}
		out.push_back({ h, b });
	}
	return true;
}

void gather(std::vector<Box> &rects, Box r)
{
	if (r.empty())
		return;
	for (size_t i = 0; i < rects.size(); )
	{
		const Box both = rects[i].with(r);
		if (both.area() <= rects[i].area() + r.area() + WORTH)
		{
			r = both;
			rects.erase(rects.begin() + long(i));
			i = 0;
		}
		else
			i++;
	}
	rects.push_back(r);
}

/* what came and what went; false where the same things are drawn in another order */
bool changes(const std::vector<Item> &was, const std::vector<Item> &is, std::vector<Box> &rects)
{
	size_t from = 0, was_to = was.size(), is_to = is.size();
	while (from < was_to && from < is_to && was[from].what == is[from].what)
		from++;
	while (was_to > from && is_to > from && was[was_to - 1].what == is[is_to - 1].what)
	{
		was_to--;
		is_to--;
	}
	std::unordered_map<uint64_t, int> count;
	for (size_t i = from; i < was_to; i++)
		count[was[i].what]++;
	std::vector<uint64_t> stay;
	for (size_t i = from; i < is_to; i++)
		if (auto it = count.find(is[i].what); it != count.end() && it->second > 0)
		{
			it->second--;
			stay.push_back(is[i].what);
		}
		else
			gather(rects, is[i].box);
	// of the old ones alike, the last are those that went
	std::unordered_map<uint64_t, int> left;
	for (size_t i = from; i < is_to; i++)
		left[is[i].what]++;
	size_t k = 0;
	for (size_t i = from; i < was_to; i++)
		if (auto it = left.find(was[i].what); it != left.end() && it->second > 0)
		{
			it->second--;
			if (k >= stay.size() || stay[k++] != was[i].what)
				return false;
		}
		else
			gather(rects, was[i].box);
	while (rects.size() > RECTS)
	{
		size_t a = 0, b = 1;
		float least = 1e30f;
		for (size_t i = 0; i < rects.size(); i++)
			for (size_t j = i + 1; j < rects.size(); j++)
				if (const float more = rects[i].with(rects[j]).area() - rects[i].area() - rects[j].area(); more < least)
				{
					least = more;
					a = i;
					b = j;
				}
		const Box both = rects[a].with(rects[b]);
		rects.erase(rects.begin() + long(b));
		rects.erase(rects.begin() + long(a));
		gather(rects, both);
	}
	return true;
}

void buffers_drop()
{
	if (d.fbo)
		glDeleteFramebuffers(1, &d.fbo);
	if (d.color)
		glDeleteTextures(1, &d.color);
	if (d.stencil)
		glDeleteRenderbuffers(1, &d.stencil);
	d.fbo = d.color = d.stencil = 0;
	d.width = d.height = 0;
}

bool buffers_make(int width, int height)
{
	if (d.fbo && width == d.width && height == d.height)
		return true;
	buffers_drop();
	d.whole = true;
	glGenTextures(1, &d.color);
	glBindTexture(GL_TEXTURE_2D, d.color);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glBindTexture(GL_TEXTURE_2D, 0);
	glGenRenderbuffers(1, &d.stencil);
	glBindRenderbuffer(GL_RENDERBUFFER, d.stencil);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
	glBindRenderbuffer(GL_RENDERBUFFER, 0);
	glGenFramebuffers(1, &d.fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, d.fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, d.color, 0);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, d.stencil);
	const bool made = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	if (!made)
	{
		buffers_drop();
		return false;
	}
	d.width = width;
	d.height = height;
	return true;
}

/* the commands without the drawing that does not touch a rectangle; the state and the paths stay */
qdom_commands_t part_of(const qdom_commands_t &c, const Box &r)
{
	d.part.clear();
	size_t item = 0;
	for (size_t i = 0; i < c.count; )
	{
		const int o = int(c.data[i]);
		const size_t n = size_t(length_of(o)) + 1;
		if (!draws(o) || d.now[item++].box.meets(r))
			d.part.insert(d.part.end(), c.data + i, c.data + i + n);
		i += n;
	}
	qdom_commands_t out = c;
	out.data = d.part.data();
	out.count = d.part.size();
	return out;
}

} // namespace

extern "C"
{

bool xv_window_asked()
{
	return d.display && XPending(d.display) > 0;
}

void __wrap_glDisable(GLenum what)
{
	if (what != GL_SCISSOR_TEST || !cutting)
		__real_glDisable(what);
}

qdom_gl_t *__wrap_qdom_gl_create(qdom_t *dom)
{
	qdom_gl_t *gl = __real_qdom_gl_create(dom);
	if (!gl || d.gl)
		return gl;                     // a second window's (a child's): as the library draws it
	d.gl = gl;
	d.whole = true;
	d.taker = dom->sink;
	dom->sink = take_picture;
	return gl;
}

void __wrap_qdom_gl_destroy(qdom_gl_t *gl)
{
	if (gl && gl == d.gl)
	{
		buffers_drop();
		if (d.gc)
			XFreeGC(d.display, d.gc);
		d = Damage();
	}
	__real_qdom_gl_destroy(gl);
}

void __wrap_qdom_gl_draw(qdom_gl_t *gl, const qdom_commands_t *c, double width, double height, double scale)
{
	const int w = int(std::lrint(width * scale)), h = int(std::lrint(height * scale));
	if (gl != d.gl || !c || w <= 0 || h <= 0 || !buffers_make(w, h))
	{
		__real_qdom_gl_draw(gl, c, width, height, scale);
		return;
	}
	std::vector<Box> rects;
	const bool read = items_of(*c, d.now);
	if (!read || d.whole || scale != d.scale || !changes(d.last, d.now, rects))
		rects.assign(1, Box{ 0, 0, float(width), float(height) });
	glBindFramebuffer(GL_FRAMEBUFFER, d.fbo);
	for (const Box &r : rects)
	{
		const int x0 = std::max(0, int(std::floor(r.x0 * scale))), y0 = std::max(0, int(std::floor(r.y0 * scale)));
		const int x1 = std::min(w, int(std::ceil(r.x1 * scale))), y1 = std::min(h, int(std::ceil(r.y1 * scale)));
		if (x0 >= x1 || y0 >= y1)
			continue;
		glEnable(GL_SCISSOR_TEST);
		glScissor(x0, h - y1, x1 - x0, y1 - y0);
		cutting = true;
		const Box cut { float(x0 / scale), float(y0 / scale), float(x1 / scale), float(y1 / scale) };
		const qdom_commands_t part = read ? part_of(*c, cut) : *c;
		__real_qdom_gl_draw(gl, &part, width, height, scale);
		cutting = false;
		__real_glDisable(GL_SCISSOR_TEST);
		d.fresh.push_back({ x0, y0, x1 - x0, y1 - y0 });
	}
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	d.drawn = true;
	d.whole = !read;
	d.scale = scale;
	d.last.swap(d.now);
}

int __wrap_XNextEvent(Display *display, XEvent *event)
{
	const int r = __real_XNextEvent(display, event);
	if (event->type == Expose && event->xexpose.window == d.window)
		d.lost = true;
	return r;
}

/* the library shows its window's frame: the rectangles drawn, put there as pictures */
void __wrap_glXSwapBuffers(Display *display, GLXDrawable window)
{
	if (!d.drawn || !d.fbo)
	{
		__real_glXSwapBuffers(display, window);
		return;
	}
	d.drawn = false;
	if (d.lost)
		d.fresh.assign(1, { 0, 0, d.width, d.height });
	d.lost = false;
	if (d.window != window)
	{
		d.display = display;
		d.window = window;
		d.gc = XCreateGC(display, window, 0, nullptr);
		XGetWindowAttributes(display, window, &d.about);
		XSetWindowAttributes keep;
		keep.backing_store = WhenMapped;
		XChangeWindowAttributes(display, window, CWBackingStore, &keep);
	}
	glBindFramebuffer(GL_FRAMEBUFFER, d.fbo);
	glPixelStorei(GL_PACK_ALIGNMENT, 4);
	for (const Damage::Pixels &r : d.fresh)
	{
		const size_t w = size_t(r.w), h = size_t(r.h);
		d.copy.resize(w * h);
		d.row.resize(w);
		glReadPixels(r.x, d.height - r.y - r.h, r.w, r.h, GL_BGRA, GL_UNSIGNED_BYTE, d.copy.data());
		// OpenGL's rows go from the bottom up
		for (size_t y = 0; y < h / 2; y++)
		{
			uint32_t *a = &d.copy[y * w], *b = &d.copy[(h - 1 - y) * w];
			std::memcpy(d.row.data(), a, w * 4);
			std::memcpy(a, b, w * 4);
			std::memcpy(b, d.row.data(), w * 4);
		}
		XImage *image = XCreateImage(display, d.about.visual, unsigned(d.about.depth), ZPixmap, 0,
		                             reinterpret_cast<char *>(d.copy.data()), unsigned(r.w), unsigned(r.h), 32, r.w * 4);
		if (!image)
			continue;
		XPutImage(display, window, d.gc, image, 0, 0, r.x, r.y, unsigned(r.w), unsigned(r.h));
		image->data = nullptr;         // the vector's
		XDestroyImage(image);
	}
	d.fresh.clear();
	XFlush(display);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

}
