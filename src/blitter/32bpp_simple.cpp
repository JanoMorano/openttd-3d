/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file 32bpp_simple.cpp Implementation of the simple 32 bpp blitter. */

#include "../stdafx.h"
#include "../zoom_func.h"
#include "../palette_func.h"
#include "../fontcache/truetypefontcache.h"
#include "32bpp_simple.hpp"

#if defined(WITH_WORLD3D_ENGINE)
#include "../video/cocoa/world3d_gui_matte_observer.h"
#endif

#include "../table/sprites.h"

#include "../safeguards.h"

/** Instantiation of the simple 32bpp blitter factory. */
static FBlitter_32bppSimple iFBlitter_32bppSimple;

std::vector<uint8_t> Blitter_32bppSimple::CopyFontFaceAlpha(const Sprite &sprite) const
{
	const auto *pixels = reinterpret_cast<const Pixel *>(sprite.data);
	std::vector<uint8_t> alpha(size_t(sprite.width) * sprite.height);
	for (size_t i = 0; i < alpha.size(); ++i) alpha[i] = pixels[i].m == FACE_COLOUR ? pixels[i].a : 0;
	return alpha;
}

void Blitter_32bppSimple::Draw(Blitter::BlitterParams *bp, BlitterMode mode, ZoomLevel zoom)
{
	this->DrawInternal(bp, mode, zoom);

#if defined(WITH_WORLD3D_ENGINE)
	if (ShouldMirrorWorld3DGuiMatteObserver()) {
		void *black, *white;
		if (MapWorld3DGuiMatteObserverDestination(bp->dst, bp->left, bp->top, bp->width, bp->height, bp->pitch, black, white)) {
			Blitter::BlitterParams black_params = *bp, white_params = *bp;
			black_params.dst = black;
			white_params.dst = white;
			this->DrawInternal(&black_params, mode, zoom);
			this->DrawInternal(&white_params, mode, zoom);
		}
	}
#endif
}

void Blitter_32bppSimple::DrawInternal(Blitter::BlitterParams *bp, BlitterMode mode, ZoomLevel zoom)
{
	const Blitter_32bppSimple::Pixel *src, *src_line;
	Colour *dst, *dst_line;

	/* Find where to start reading in the source sprite */
	src_line = (const Blitter_32bppSimple::Pixel *)bp->sprite + (bp->skip_top * bp->sprite_width + bp->skip_left) * ScaleByZoom(1, zoom);
	dst_line = (Colour *)bp->dst + bp->top * bp->pitch + bp->left;

	for (int y = 0; y < bp->height; y++) {
		dst = dst_line;
		dst_line += bp->pitch;

		src = src_line;
		src_line += bp->sprite_width * ScaleByZoom(1, zoom);

		for (int x = 0; x < bp->width; x++) {
			switch (mode) {
				case BlitterMode::ColourRemap:
					/* In case the m-channel is zero, do not remap this pixel in any way */
					if (src->m == 0) {
						if (src->a != 0) *dst = ComposeColourRGBA(src->r, src->g, src->b, src->a, *dst);
					} else {
						if (bp->remap[src->m] != 0) *dst = ComposeColourPA(AdjustBrightness(this->LookupColourInPalette(bp->remap[src->m]), src->v), src->a, *dst);
					}
					break;

				case BlitterMode::CrashRemap:
					if (src->m == 0) {
						if (src->a != 0) {
							uint8_t g = MakeDark(src->r, src->g, src->b);
							*dst = ComposeColourRGBA(g, g, g, src->a, *dst);
						}
					} else {
						if (bp->remap[src->m] != 0) *dst = ComposeColourPA(AdjustBrightness(this->LookupColourInPalette(bp->remap[src->m]), src->v), src->a, *dst);
					}
					break;

				case BlitterMode::BlackRemap:
					if (src->a != 0) {
						*dst = Colour(0, 0, 0);
					}
					break;

				case BlitterMode::Transparent:
					/* Make the current colour a bit more black, so it looks like this image is transparent */
					if (src->a != 0) {
						*dst = MakeTransparent(*dst, 192);
					}
					break;

				case BlitterMode::TransparentRemap:
					/* Apply custom transparency remap. */
					if (src->a != 0) {
						*dst = this->LookupColourInPalette(bp->remap[GetNearestColourIndex(*dst)]);
					}
					break;

				default:
					if (src->a != 0) *dst = ComposeColourRGBA(src->r, src->g, src->b, src->a, *dst);
					break;
			}
			dst++;
			src += ScaleByZoom(1, zoom);
		}
	}
}

void Blitter_32bppSimple::DrawColourMappingRect(void *dst, int width, int height, PaletteID pal)
{
	this->DrawColourMappingRectInternal(dst, width, height, pal, _screen.pitch);

#if defined(WITH_WORLD3D_ENGINE)
	if (ShouldMirrorWorld3DGuiMatteObserver()) {
		void *black, *white;
		if (MapWorld3DGuiMatteObserverDestination(dst, 0, 0, width, height, _screen.pitch, black, white)) {
			this->DrawColourMappingRectInternal(black, width, height, pal, _screen.pitch);
			this->DrawColourMappingRectInternal(white, width, height, pal, _screen.pitch);
		}
	}
#endif
}

void Blitter_32bppSimple::DrawColourMappingRectInternal(void *dst, int width, int height, PaletteID pal, int pitch)
{
	Colour *udst = (Colour *)dst;

	if (pal == PALETTE_TO_TRANSPARENT) {
		do {
			for (int i = 0; i != width; i++) {
				*udst = MakeTransparent(*udst, 154);
				udst++;
			}
			udst = udst - width + pitch;
		} while (--height);
		return;
	}
	if (pal == PALETTE_NEWSPAPER) {
		do {
			for (int i = 0; i != width; i++) {
				*udst = MakeGrey(*udst);
				udst++;
			}
			udst = udst - width + pitch;
		} while (--height);
		return;
	}

	Debug(Facility::Misc, Severity::Critical, "32bpp blitter doesn't know how to draw this colour table ('{}')", pal);
}

void Blitter_32bppSimple::SetPixel(void *video, int x, int y, PixelColour colour)
{
	Blitter_32bppBase::SetPixel(video, x, y, colour);
#if defined(WITH_WORLD3D_ENGINE)
	if (ShouldMirrorWorld3DGuiMatteObserver()) {
		void *black, *white;
		if (MapWorld3DGuiMatteObserverDestination(video, x, y, 1, 1, _screen.pitch, black, white)) {
			Blitter_32bppBase::SetPixel(black, x, y, colour);
			Blitter_32bppBase::SetPixel(white, x, y, colour);
		}
	}
#endif
}

void Blitter_32bppSimple::DrawRect(void *video, int width, int height, PixelColour colour)
{
	Blitter_32bppBase::DrawRect(video, width, height, colour);
#if defined(WITH_WORLD3D_ENGINE)
	if (ShouldMirrorWorld3DGuiMatteObserver()) {
		void *black, *white;
		if (MapWorld3DGuiMatteObserverDestination(video, 0, 0, width, height, _screen.pitch, black, white)) {
			Blitter_32bppBase::DrawRect(black, width, height, colour);
			Blitter_32bppBase::DrawRect(white, width, height, colour);
		}
	}
#endif
}

void Blitter_32bppSimple::DrawLine(void *video, int x, int y, int x2, int y2, int screen_width, int screen_height, PixelColour colour, int width, int dash)
{
	Blitter_32bppBase::DrawLine(video, x, y, x2, y2, screen_width, screen_height, colour, width, dash);
#if defined(WITH_WORLD3D_ENGINE)
	if (ShouldMirrorWorld3DGuiMatteObserver()) {
		void *black, *white;
		if (!MapWorld3DGuiMatteObserverDestination(video, 0, 0, screen_width, screen_height, _screen.pitch, black, white)) return;
		Blitter_32bppBase::DrawLine(black, x, y, x2, y2, screen_width, screen_height, colour, width, dash);
		Blitter_32bppBase::DrawLine(white, x, y, x2, y2, screen_width, screen_height, colour, width, dash);
	}
#endif
}

void Blitter_32bppSimple::CopyFromBuffer(void *video, const void *src, int width, int height)
{
	Blitter_32bppBase::CopyFromBuffer(video, src, width, height);
#if defined(WITH_WORLD3D_ENGINE)
	RejectWorld3DGuiMatteObserverOperation(World3DGuiMatteObserverRejection::CopyFromBuffer);
#endif
}

void Blitter_32bppSimple::CopyToBuffer(const void *video, void *dst, int width, int height)
{
	Blitter_32bppBase::CopyToBuffer(video, dst, width, height);
}

void Blitter_32bppSimple::CopyImageToBuffer(const void *video, void *dst, int width, int height, int dst_pitch)
{
	Blitter_32bppBase::CopyImageToBuffer(video, dst, width, height, dst_pitch);
}

void Blitter_32bppSimple::ScrollBuffer(void *video, int &left, int &top, int &width, int &height, int scroll_x, int scroll_y)
{
	Blitter_32bppBase::ScrollBuffer(video, left, top, width, height, scroll_x, scroll_y);
#if defined(WITH_WORLD3D_ENGINE)
	RejectWorld3DGuiMatteObserverOperation(World3DGuiMatteObserverRejection::ScrollBuffer);
#endif
}

Sprite *Blitter_32bppSimple::Encode(SpriteType, const SpriteLoader::SpriteCollection &sprite, SpriteAllocator &allocator)
{
	const auto &root_sprite = sprite.Root();
	Blitter_32bppSimple::Pixel *dst;
	Sprite *dest_sprite = allocator.Allocate<Sprite>(sizeof(*dest_sprite) + static_cast<size_t>(root_sprite.height) * static_cast<size_t>(root_sprite.width) * sizeof(*dst));

	dest_sprite->height = root_sprite.height;
	dest_sprite->width = root_sprite.width;
	dest_sprite->x_offs = root_sprite.x_offs;
	dest_sprite->y_offs = root_sprite.y_offs;

	dst = reinterpret_cast<Blitter_32bppSimple::Pixel *>(dest_sprite->data);
	SpriteLoader::CommonPixel *src = reinterpret_cast<SpriteLoader::CommonPixel *>(root_sprite.data);

	for (int i = 0; i < root_sprite.height * root_sprite.width; i++) {
		if (src->m == 0) {
			dst[i].r = src->r;
			dst[i].g = src->g;
			dst[i].b = src->b;
			dst[i].a = src->a;
			dst[i].m = 0;
			dst[i].v = 0;
		} else {
			/* Get brightest value */
			uint8_t rgb_max = std::max({src->r, src->g, src->b});

			/* Black pixel (8bpp or old 32bpp image), so use default value */
			if (rgb_max == 0) rgb_max = DEFAULT_BRIGHTNESS;
			dst[i].v = rgb_max;

			/* Pre-convert the mapping channel to a RGB value */
			Colour colour = AdjustBrightness(this->LookupColourInPalette(src->m), dst[i].v);
			dst[i].r = colour.r;
			dst[i].g = colour.g;
			dst[i].b = colour.b;
			dst[i].a = src->a;
			dst[i].m = src->m;
		}
		src++;
	}

	return dest_sprite;
}
