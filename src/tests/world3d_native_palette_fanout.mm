/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#import <Cocoa/Cocoa.h>
#include "../3rdparty/catch2/catch.hpp"
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/world3d_cocoa_view_adapter.h"
#include "../video/null_v.h"
#include "../blitter/32bpp_anim.hpp"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../world3d/world3d.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../road.h"
#include "../openttd.h"
#include "../palette_func.h"
#include "mock_fontcache.h"
#include "../safeguards.h"

extern TileIndex _cur_tileloop_tile;
using namespace World3D::Snapshot;
namespace {
struct Counts {unsigned deliveries=0,dirty=0,none_deliveries=0;Palette delivered{};std::array<int,4> rect{};};
class CountingNull final : public VideoDriver_Null {
	Counts &counts;
public:
	explicit CountingNull(Counts &counts):counts(counts){}
	std::optional<std::string_view> Start(const StringList &) override {return std::nullopt;}
	void MakeDirty(int x,int y,int width,int height) override {++this->counts.dirty;this->counts.rect={x,y,width,height};}
	std::string_view GetName() const override {return "w44-palette-null";}
};
class NullFactory final : public DriverFactoryBase {
	Counts &counts;
public:
	explicit NullFactory(Counts &counts):DriverFactoryBase(Driver::Type::Video,0,"w44-palette-null","W44 palette sink"),counts(counts){}
	std::unique_ptr<Driver> CreateInstance() const override {return std::make_unique<CountingNull>(this->counts);}
};
class CountingAnim final : public Blitter_32bppAnim {
	Counts &counts;
public:
	explicit CountingAnim(Counts &counts):counts(counts){}
	void PaletteAnimate(const Palette &palette) override {++this->counts.deliveries;this->counts.delivered=palette;Blitter_32bppAnim::PaletteAnimate(palette);}
};
class AnimFactory final : public BlitterFactory {
	Counts &counts;
public:
	explicit AnimFactory(Counts &counts):BlitterFactory("w44-palette-anim","W44 counting native Anim"),counts(counts){}
	std::unique_ptr<Blitter> CreateInstance() override {return std::make_unique<CountingAnim>(this->counts);}
};
class CountingNone final : public Blitter_32bppSimple {
	Counts &counts;
public:
	explicit CountingNone(Counts &counts):counts(counts){}
	void PaletteAnimate(const Palette &) override {++this->counts.none_deliveries;}
};
class NoneFactory final : public BlitterFactory {
	Counts &counts;
public:
	explicit NoneFactory(Counts &counts):BlitterFactory("w44-palette-none","W44 counting None"),counts(counts){}
	std::unique_ptr<Blitter> CreateInstance() override {return std::make_unique<CountingNone>(this->counts);}
};
class ExposedQuartz final : public VideoDriver_CocoaQuartz {public:using VideoDriver_CocoaQuartz::CheckPaletteAnim;};
struct Restore {
	DrawPixelInfo screen=_screen;Palette palette=_cur_palette;GameMode mode=_game_mode;PauseModes pause=_pause_mode;
	LandscapeType climate=_settings_game.game_creation.landscape;TileIndex tileloop=_cur_tileloop_tile;bool disabled=_screen_disable_anim;
	std::string video=VideoDriver::GetInstance()?std::string(VideoDriver::GetInstance()->GetName()):"null";
	std::string blitter=BlitterFactory::GetCurrentBlitter()?std::string(BlitterFactory::GetCurrentBlitter()->GetName()):"null";
	~Restore(){StopTickSnapshotSource();World3D::Invalidate();DriverFactoryBase::SelectDriver(this->video,Driver::Type::Video);BlitterFactory::SelectBlitter(this->blitter);_screen=this->screen;_cur_palette=this->palette;_game_mode=this->mode;_pause_mode=this->pause;_settings_game.game_creation.landscape=this->climate;_cur_tileloop_tile=this->tileloop;_screen_disable_anim=this->disabled;}
};
struct BorrowedAux {
	Blitter &blitter;Blitter::AnimationTarget previous;bool active;
	BorrowedAux(Blitter &blitter,uint16_t *data):blitter(blitter),previous{data,3,2,8},active(blitter.ExchangeAnimationTarget(this->previous)){}
	~BorrowedAux(){if(this->active)this->blitter.ExchangeAnimationTarget(this->previous);}
};
void NativeSource()
{
	StopTickSnapshotSource();Map::Allocate(64,64);ResetRoadTypes();_cur_tileloop_tile=TileIndex{1};
	for(auto tile:Map::Iterate()){if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,0);}
	_game_mode=GameMode::Editor;_pause_mode={};_settings_game.game_creation.landscape=LandscapeType::Temperate;World3D::Invalidate();
	const auto ticket=BeginIndexedGraphicsReload();REQUIRE(CompleteIndexedGraphicsReload(ticket));REQUIRE(PublishAfterGameTick());
}
void Pixel(const Colour &pixel,uint8_t r,uint8_t g,uint8_t b){CHECK(pixel.r==r);CHECK(pixel.g==g);CHECK(pixel.b==b);CHECK(pixel.a==255);}
}

TEST_CASE("W44-008 native palette fanout uses sole Cocoa delivery with real Anim", "[.native-palette]")
{
	/* Explicit fresh-process filter: public factories cannot restore null active
	 * selections, so those are replaced with ordinary null selections on exit. */
	REQUIRE(VideoDriver::GetInstance()==nullptr);REQUIRE(BlitterFactory::GetCurrentBlitter()==nullptr);
	/* Null-driver restoration can resize GUI scalars and clear font caches. */
	MockFontCache::InitializeFontCaches();
	Counts counts;NullFactory video_factory(counts);AnimFactory anim_factory(counts);NoneFactory none_factory(counts);
	std::vector<Colour> screen(5*2,Colour(1,2,3,255));std::array<uint16_t,16> aux{};Restore restore;
	DriverFactoryBase::SelectDriver("w44-palette-null",Driver::Type::Video);NativeSource();
	_screen={screen.data(),0,0,3,2,5,ZoomLevel::Min};_screen_disable_anim=false;
	for(unsigned i=0;i<256;++i)_cur_palette.palette[i]=Colour(uint8_t(i),uint8_t(i^0xa5),uint8_t(255-i),i?255:0);
	_cur_palette.palette[227]=Colour(80,120,160,255);_cur_palette.first_dirty=227;_cur_palette.count_dirty=0;
	const auto source=CurrentIndexedSourceStamp();REQUIRE(source.source_epoch!=0);ExposedQuartz quartz;
	{
		auto *anim=BlitterFactory::SelectBlitter("w44-palette-anim");REQUIRE(anim);BorrowedAux borrowed(*anim,aux.data());REQUIRE(borrowed.active);
		aux[0]=0x80e3;aux[1]=0x40e3;aux[8]=0x800a;const auto tags=aux;
		quartz.CheckPaletteAnim();CHECK(counts.deliveries==1);CHECK(counts.dirty==1);CHECK(counts.rect==std::array<int,4>{0,0,3,2});CHECK(aux==tags);Pixel(screen[0],80,120,160);Pixel(screen[1],40,60,80);
		auto cached=ReadIndexedPalette(source.source_epoch);REQUIRE(cached);const auto initial_revision=cached->palette_revision;REQUIRE(initial_revision!=0);
		for(unsigned i=0;i<256;++i){CAPTURE(i);CHECK(cached->rgba[4*i]==(i==227?80:uint8_t(i)));CHECK(cached->rgba[4*i+1]==(i==227?120:uint8_t(i^0xa5)));CHECK(cached->rgba[4*i+2]==(i==227?160:uint8_t(255-i)));CHECK(cached->rgba[4*i+3]==(i?255:0));}
		CHECK(_cur_palette.count_dirty==0);_pause_mode.Set(PauseMode::Normal);const auto paused=_pause_mode;
		quartz.CheckPaletteAnim();CHECK(counts.deliveries==1);CHECK(counts.dirty==1);CHECK(_pause_mode==paused);CHECK(ReadIndexedPalette(source.source_epoch)->palette_revision==initial_revision);
		/* Dirty0 attachment reads an owned cache, without invoking the consumer. */
		cached->rgba.fill(9);_cur_palette.palette[17]=Colour(7,8,9,255);const auto late=ReadIndexedPalette(source.source_epoch);REQUIRE(late);CHECK(late->rgba[4*17]==17);CHECK(late->palette_revision==initial_revision);CHECK(counts.deliveries==1);
		_cur_palette.palette[227]=Colour(100,140,180,255);_cur_palette.first_dirty=227;_cur_palette.count_dirty=1;
		quartz.CheckPaletteAnim();CHECK(counts.deliveries==2);CHECK(counts.dirty==2);CHECK(counts.delivered.first_dirty==227);CHECK(counts.delivered.count_dirty==1);Pixel(screen[0],100,140,180);Pixel(screen[1],50,70,90);CHECK(aux==tags);CHECK(_pause_mode==paused);
		const auto dirty=ReadIndexedPalette(source.source_epoch);REQUIRE(dirty);CHECK(dirty->palette_revision==initial_revision+1);CHECK(dirty->rgba[4*227]==100);CHECK(dirty->rgba[4*17]==7);CHECK(late->rgba[4*227]==80);
		quartz.CheckPaletteAnim();CHECK(counts.deliveries==2);CHECK(counts.dirty==2);
		const auto reload=BeginIndexedGraphicsReload();CHECK_FALSE(ReadIndexedPalette(source.source_epoch));REQUIRE(CompleteIndexedGraphicsReload(reload));REQUIRE(PublishAfterGameTick());const auto next=CurrentIndexedSourceStamp();CHECK(next.world_epoch==source.world_epoch);REQUIRE(next.source_epoch!=source.source_epoch);
		CHECK(_cur_palette.count_dirty==0);quartz.CheckPaletteAnim();CHECK(counts.deliveries==3);CHECK(counts.dirty==3);CHECK(counts.delivered.first_dirty==0);CHECK(counts.delivered.count_dirty==256);CHECK(aux==tags);
		const auto reloaded=ReadIndexedPalette(next.source_epoch);REQUIRE(reloaded);CHECK(reloaded->rgba[4*227]==100);CHECK_FALSE(ReadIndexedPalette(source.source_epoch));quartz.CheckPaletteAnim();CHECK(counts.deliveries==3);CHECK(counts.dirty==3);
		/* Direct matte-style recolour must not impersonate a native delivery. */
		Palette supplied=counts.delivered;supplied.palette[227]=Colour(60,80,100,173);supplied.first_dirty=supplied.count_dirty=0;
		REQUIRE(anim->RecolourAnimationTarget(supplied));CHECK(counts.deliveries==3);CHECK(counts.dirty==3);CHECK(aux==tags);CHECK(_cur_palette.count_dirty==0);
		CHECK(screen[0].r==60);CHECK(screen[0].g==80);CHECK(screen[0].b==100);CHECK(screen[0].a==173);CHECK(screen[1].r==30);CHECK(screen[1].g==40);CHECK(screen[1].b==50);CHECK(screen[1].a==173);
		_cur_palette.first_dirty=227;_cur_palette.count_dirty=1;quartz.CheckPaletteAnim();CHECK(counts.deliveries==4);CHECK(counts.dirty==4);Pixel(screen[0],100,140,180);CHECK(aux==tags);
	}
	REQUIRE(BlitterFactory::SelectBlitter("w44-palette-none"));const auto before=screen;const auto previous_dirty=counts.dirty;
	_cur_palette.palette[227]=Colour(11,22,33,255);_cur_palette.first_dirty=227;_cur_palette.count_dirty=1;quartz.CheckPaletteAnim();
	CHECK(counts.none_deliveries==0);CHECK(counts.deliveries==4);CHECK(counts.dirty==previous_dirty);CHECK(before==screen);CHECK(_cur_palette.count_dirty==0);
	const auto none=ReadIndexedPalette(CurrentIndexedSourceStamp().source_epoch);REQUIRE(none);CHECK(none->rgba[4*227]==11);CHECK(none->rgba[4*227+1]==22);CHECK(none->rgba[4*227+2]==33);
}

TEST_CASE("W44-008 Cocoa animated GUI finalizes sole palette delivery across world lifetimes", "[.native-palette]")
{
	REQUIRE([NSThread isMainThread]);REQUIRE(VideoDriver::GetInstance()==nullptr);REQUIRE(BlitterFactory::GetCurrentBlitter()==nullptr);
	REQUIRE(GetWorld3DCocoaViewAdapter().GetHandle().view==nullptr);MockFontCache::InitializeFontCaches();
	Counts counts;NullFactory video_factory(counts);AnimFactory anim_factory(counts);NoneFactory none_factory(counts);
	std::vector<Colour> screen(5*2,Colour(1,2,3,255));std::array<uint16_t,16> aux{};Restore restore;
	DriverFactoryBase::SelectDriver("w44-palette-null",Driver::Type::Video);NativeSource();
	_screen={screen.data(),0,0,3,2,5,ZoomLevel::Min};_screen_disable_anim=false;
	for(unsigned i=0;i<256;++i)_cur_palette.palette[i]=Colour(uint8_t(i),uint8_t(i^0xa5),uint8_t(255-i),i?255:0);
	_cur_palette.palette[227]=Colour(80,120,160,255);_cur_palette.first_dirty=227;_cur_palette.count_dirty=0;
	ExposedQuartz quartz;
	struct ViewLease {
		ExposedQuartz &driver;NSView *view=[[NSView alloc] initWithFrame:NSMakeRect(0,0,3,2)];
		~ViewLease(){driver.world3d_gui_runtime_overlay.reset();driver.cocoaview=nil;GetWorld3DCocoaViewAdapter().Invalidate();[view release];}
	} view{quartz};
	REQUIRE(view.view);CHECK(view.view.window==nil);quartz.cocoaview=(OTTD_CocoaView *)view.view;
	REQUIRE(GetWorld3DCocoaViewAdapter().Bind(view.view));
	quartz.world3d_gui_runtime_overlay=std::make_unique<World3DGuiRuntimeOverlayCollector>();
	const auto end_input=[&] {
		const auto logical=view.view.bounds,drawable=[view.view convertRectToBacking:logical];
		World3DGuiRuntimeOverlayEndInput input{uint32_t(logical.size.width),uint32_t(logical.size.height),uint32_t(drawable.size.width),uint32_t(drawable.size.height),GetWorld3DCocoaViewAdapter().GetHandle().generation,true};
		input.graphics_epoch=CurrentIndexedSourceStamp().graphics_epoch;return input;
	};
	const auto pending=[&] {
		const auto stamp=CurrentIndexedSourceStamp();REQUIRE(stamp.graphics_ready);const auto end=end_input();
		auto *anim=BlitterFactory::GetCurrentBlitter();REQUIRE(anim);
		World3DGuiRuntimeOverlayBeginInput begin{anim,reinterpret_cast<uint8_t *>(screen.data()),3,2,5,end.logical_width,end.logical_height,end.drawable_width,end.drawable_height,end.generation,{0,0,3,2},true};begin.graphics_epoch=stamp.graphics_epoch;
		REQUIRE(quartz.world3d_gui_runtime_overlay->Begin(begin).error==World3DGuiRuntimeOverlayError::None);
		anim->SetPixel(screen.data(),1,1,PixelColour{227});REQUIRE(quartz.world3d_gui_runtime_overlay->End(end).error==World3DGuiRuntimeOverlayError::None);
		REQUIRE(quartz.world3d_gui_runtime_overlay->IsPending());CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
	};
	const auto consume=[&](uint8_t r,uint8_t g,uint8_t b) {
		World3DGuiRuntimeOverlayError error;auto publication=quartz.world3d_gui_runtime_overlay->Consume(true,error);REQUIRE(publication);CHECK(error==World3DGuiRuntimeOverlayError::None);
		CHECK_FALSE(quartz.world3d_gui_runtime_overlay->IsPending());CHECK_FALSE(quartz.world3d_gui_frame_discarded);
		REQUIRE(quartz.world3d_gui_palette);CHECK(publication->graphics_epoch==quartz.world3d_gui_palette->graphics_epoch);CHECK(publication->palette_revision==quartz.world3d_gui_palette->palette_revision);
		const size_t pixel=(size_t(publication->overlay.height/2)*publication->overlay.pitch+publication->overlay.width/3)*4;
		CHECK(publication->overlay.premultiplied_rgba[pixel]==r);CHECK(publication->overlay.premultiplied_rgba[pixel+1]==g);CHECK(publication->overlay.premultiplied_rgba[pixel+2]==b);CHECK(publication->overlay.premultiplied_rgba[pixel+3]==255);
		return publication;
	};
	const auto rejected=[&] {
		const auto serial=quartz.world3d_gui_runtime_overlay->PublicationSerial();CHECK_FALSE(quartz.FinalizeWorld3DGuiRuntimeOverlay());
		CHECK(quartz.world3d_gui_frame_discarded);CHECK_FALSE(quartz.world3d_gui_runtime_overlay->IsPending());CHECK(quartz.world3d_gui_runtime_overlay->PublicationSerial()==serial);
		World3DGuiRuntimeOverlayError error;CHECK_FALSE(quartz.world3d_gui_runtime_overlay->Consume(true,error));
	};
	const auto initial=CurrentIndexedSourceStamp();REQUIRE(initial.graphics_ready);REQUIRE(initial.source_epoch!=0);
	{
		auto *anim=BlitterFactory::SelectBlitter("w44-palette-anim");REQUIRE(anim);BorrowedAux borrowed(*anim,aux.data());REQUIRE(borrowed.active);
		quartz.CheckPaletteAnim();REQUIRE(quartz.world3d_gui_palette);CHECK(counts.deliveries==1);CHECK(counts.dirty==1);CHECK(quartz.world3d_gui_palette_revision==1);
		CHECK(quartz.world3d_gui_palette->graphics_epoch==initial.graphics_epoch);CHECK(quartz.world3d_gui_palette->palette_revision==quartz.world3d_gui_palette_revision);
		for(unsigned i=0;i<256;++i){CAPTURE(i);const auto &rgba=quartz.world3d_gui_palette->rgba;CHECK(rgba[4*i]==(i==227?80:uint8_t(i)));CHECK(rgba[4*i+1]==(i==227?120:uint8_t(i^0xa5)));CHECK(rgba[4*i+2]==(i==227?160:uint8_t(255-i)));CHECK(rgba[4*i+3]==(i?255:0));}
		auto copied=*quartz.world3d_gui_palette;copied.rgba.fill(9);CHECK(quartz.world3d_gui_palette->rgba[4*17]==17);
		pending();quartz.CheckPaletteAnim();const auto first=consume(80,120,160);const auto old_pixels=first->overlay.premultiplied_rgba;CHECK(counts.deliveries==1);CHECK(counts.dirty==1);
		/* A native delivery after End recolours pending mattes from that delivery. */
		pending();_cur_palette.palette[227]=Colour(100,140,180,255);_cur_palette.first_dirty=227;_cur_palette.count_dirty=1;
		quartz.CheckPaletteAnim();consume(100,140,180);CHECK(counts.deliveries==2);CHECK(counts.dirty==2);CHECK(quartz.world3d_gui_palette_revision==2);CHECK(first->overlay.premultiplied_rgba==old_pixels);
		pending();_cur_palette.palette[227]=Colour(3,5,7,255);CHECK(_cur_palette.count_dirty==0);
		REQUIRE(quartz.FinalizeWorld3DGuiRuntimeOverlay());consume(100,140,180);CHECK(counts.deliveries==2);CHECK(counts.dirty==2);
		/* Map-only invalidation removes world tickets, but not the GUI source. */
		Map::Allocate(64,64);const auto mapped=CurrentIndexedSourceStamp();CHECK(mapped.world_epoch!=initial.world_epoch);CHECK(mapped.source_epoch==0);CHECK(mapped.graphics_epoch==initial.graphics_epoch);CHECK(mapped.graphics_ready);CHECK_FALSE(ReadIndexedPalette(initial.source_epoch));
		pending();quartz.CheckPaletteAnim();consume(100,140,180);CHECK(counts.deliveries==2);CHECK(counts.dirty==2);CHECK(quartz.world3d_gui_palette_revision==2);
		pending();const auto reload=BeginIndexedGraphicsReload();CHECK_FALSE(CurrentIndexedSourceStamp().graphics_ready);rejected();quartz.CheckPaletteAnim();CHECK(counts.deliveries==2);CHECK(counts.dirty==2);
		REQUIRE(CompleteIndexedGraphicsReload(reload));CHECK(CurrentIndexedSourceStamp().graphics_ready);CHECK(CurrentIndexedSourceStamp().source_epoch==0);
		/* Ready new graphics with an old GUI sample must fail before forced copy. */
		pending();rejected();pending();quartz.CheckPaletteAnim();consume(3,5,7);CHECK(counts.deliveries==3);CHECK(counts.dirty==3);CHECK(CurrentIndexedSourceStamp().source_epoch==0);CHECK_FALSE(ReadIndexedPalette(0));CHECK(quartz.world3d_gui_palette_revision==3);CHECK(quartz.world3d_gui_palette->graphics_epoch==reload);
		pending();REQUIRE(GetWorld3DCocoaViewAdapter().Invalidate());rejected();REQUIRE(GetWorld3DCocoaViewAdapter().Bind(view.view));
		pending();quartz.CheckPaletteAnim();consume(3,5,7);CHECK(counts.deliveries==3);CHECK(counts.dirty==3);
		pending();[view.view setFrameSize:NSMakeSize(4,2)];rejected();[view.view setFrameSize:NSMakeSize(3,2)];
		pending();REQUIRE(quartz.FinalizeWorld3DGuiRuntimeOverlay());consume(3,5,7);CHECK(counts.deliveries==3);CHECK(counts.dirty==3);
		/* Restore the old borrowed native view before replacing its blitter. */
		pending();
	}
	REQUIRE(BlitterFactory::SelectBlitter("w44-palette-none"));rejected();CHECK(counts.none_deliveries==0);CHECK(counts.deliveries==3);CHECK(counts.dirty==3);
	{
		auto *anim=BlitterFactory::SelectBlitter("w44-palette-anim");REQUIRE(anim);BorrowedAux borrowed(*anim,aux.data());REQUIRE(borrowed.active);
		pending();REQUIRE(quartz.FinalizeWorld3DGuiRuntimeOverlay());consume(3,5,7);CHECK(counts.deliveries==3);CHECK(counts.dirty==3);CHECK_FALSE(quartz.world3d_gui_frame_discarded);
		const auto pause=_pause_mode;CHECK(quartz.FinalizeWorld3DGuiRuntimeOverlay());CHECK(_pause_mode==pause);CHECK(view.view.window==nil);
	}
}
