/* OpenTTD-3D, GNU GPL version 2. Bounded native lighthouse, no physical focus. */
#include "../object_base.h"
#include "../world3d/coordinate.h"
#include "../object_cmd.h"
#include "../object_map.h"
#include <set>
namespace {
struct OriginalLighthouseRuntimeProbe {
	unsigned phase=0,pose=0,reloads=0;
	bool drained=false;
	std::optional<World3DResourceCounts> resource_baseline;
	std::optional<World3D::Mat4> baseline_projection;
	std::vector<std::pair<World3D::RenderObjectKey,size_t>> baseline_proxies;
	std::set<World3D::RenderObjectKey> baseline_terrain;
	size_t baseline_batches=0;
	std::set<std::string> sampled_patches;
	uint64_t present=0;
	ObjectID object=ObjectID::Invalid();
	World3D::OpenGfxAtlas atlas;
	std::shared_ptr<const World3D::Content::CatalogPack> catalog;
	std::vector<uint64_t> map;
	Money money{};
	std::array<uint32_t,2> random{};
	std::shared_ptr<const World3D::Scene::IndexedCoverage> retained;
	World3D::Scene::IndexedCoverage retained_value;
	World3D::Picking::TerrainInspectionFrame old_frame;
	World3D::Backend::DrawablePoint picked{};
	void Unchanged(const Randomizer &interactive) const {
		OriginalNeed(OriginalMapWords()==this->map,"lighthouse observation changed map");
		OriginalNeed(Company::Get(_local_company)->money==this->money,"lighthouse observation changed money");
		OriginalNeed(this->random==std::array{_random.state[0],_random.state[1]},"lighthouse observation changed simulation RNG");
		OriginalNeed(interactive.state[0]==_interactive_random.state[0] && interactive.state[1]==_interactive_random.state[1],"lighthouse callback changed interactive RNG");
	}
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;
		if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		// The native GUI tick deliberately advances interactive RNG between callbacks.
		// Check observation itself without resetting or suppressing that native behaviour.
		const auto interactive=_interactive_random;const bool observing=this->phase!=0;
		const auto finish=[&](bool done){if(observing)this->Unchanged(interactive);return done;};
		OriginalNeed(Map::SizeX()==64 && Map::SizeY()==64 && Company::IsValidID(_local_company),"lighthouse requires approved64x64 company save");
		_cursor.in_window=false;_cursor.pos={0,0};
		if(const auto viewport=GetNativeStrategyViewport()) {
			AutoRestoreBackup smoothing(_settings_client.gui.world3d_camera_smoothing,false);
			auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;
			OriginalNeed(AdvanceStrategyNavigation(.05,false,focus,*viewport)>0,"lighthouse camera clock rejected");MarkWholeScreenDirty();
		}
		auto &runtime=*driver.world3d_landscape_runtime;World3DRuntimeFrameWitness witness{};std::string error;
		OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);
		if(witness.present_sequence<=this->present+1)return finish(false);
		if(this->phase==0) {
			CloseNonVitalWindows();ResetObjectToPlace();OriginalNeed(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"lighthouse pause failed");
			for(const auto *o:Object::Iterate())if(o->type==1){this->object=o->index;break;}
			if(this->object==ObjectID::Invalid()) {
				AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup neutral(_current_company,OWNER_NONE);
				for(uint32_t y=4;y+4<Map::SizeY() && this->object==ObjectID::Invalid();++y)for(uint32_t x=4;x+4<Map::SizeX();++x) {
					const auto tile=TileXY(x,y);if(Command<Commands::BuildObject>::Do({},tile,ObjectType(1),0).Failed())continue;
					OriginalNeed(Command<Commands::BuildObject>::Do(DoCommandFlag::Execute,tile,ObjectType(1),0).Succeeded(),"lighthouse build query/execute mismatch");this->object=Object::GetByTile(tile)->index;break;
				}
			}
			OriginalNeed(this->object!=ObjectID::Invalid(),"no legal64x64 native lighthouse site");
			OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"lighthouse setup snapshot missing");
			PackageRootResolver package;OriginalNeed(PackageRootResolver::FromExecutable(NSBundle.mainBundle.executablePath.fileSystemRepresentation,package,error),error);
			const auto loaded=LoadOpenGfxAtlas(package);OriginalNeed(bool(loaded),"lighthouse packaged atlas missing");this->atlas=loaded.Value();
			OriginalNeed(this->atlas.manifest_sha256=="602e307bcb5e023cbb39f446aedfa907705c7c78ab18b025088eea99b1d76b77","lighthouse atlas pin differs");this->catalog=OriginalCatalogPack(package);
			this->map=OriginalMapWords();this->money=Company::Get(_local_company)->money;this->random={_random.state[0],_random.state[1]};this->phase=1;
		} else {
			const auto &frame=runtime.InspectionFrame();const auto latest=Snapshot::LatestTickSnapshot();const auto stats=runtime.Statistics();
			if(!latest || frame.source!=latest || !runtime.ReadyForPresent() || stats.pending_jobs || stats.ready_batches!=stats.render_batches)return finish(false);
			if(this->phase==1) {
				const auto viewport=GetNativeStrategyViewport();const float aspect=float(frame.extent.drawable_width)/frame.extent.drawable_height;const auto camera=GetStrategyCameraState(aspect);OriginalNeed(viewport && camera,"lighthouse camera missing");
				const Backend::LogicalPoint anchor{viewport->logical.left+viewport->logical.width*.5,viewport->logical.top+viewport->logical.height*.5};
				OriginalNeed(HandleStrategyPointer(StrategyPointerAction::RotateBegin,anchor,*viewport,{Backend::PointerConsumer::World}),"lighthouse rotation rejected");
				OriginalNeed(HandleStrategyPointer(StrategyPointerAction::Drag,{anchor.x-4*(this->pose*90.f-camera->yaw),anchor.y-4*(55-camera->pitch)},*viewport,{Backend::PointerConsumer::World}),"lighthouse yaw rejected");HandleStrategyPointer(StrategyPointerAction::End,anchor,*viewport,{Backend::PointerConsumer::World});
				const auto tile=Object::Get(this->object)->location.tile;const float x=TileX(tile),y=TileY(tile),h=TileHeight(tile)*World3D::Coordinate::HEIGHT_SCALE;
				OriginalNeed(CenterOnSelectionBounds({{x-.25f,h,y-.25f},{x+1.25f,h+2,y+1.25f}},aspect),"lighthouse framing rejected");this->phase=2;this->drained=false;
			} else {
				const auto viewport=GetNativeStrategyViewport();const auto camera=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;
				if(!camera || camera->matrices.view_projection.values!=frame.camera.view_projection.values)return finish(false);
				const auto shown=GetStrategyPresentationCamera(float(frame.extent.drawable_width)/frame.extent.drawable_height);
				OriginalNeed(shown && std::abs(std::remainder(shown->yaw-this->pose*90.f,360.f))<.01f && std::abs(shown->pitch-55)<.01f,"lighthouse acknowledged pose differs");
				if(!this->drained){OriginalNeed(bool(driver.world3d_runtime_owner->WaitIdle()),"lighthouse fence drain failed");this->drained=true;this->present=witness.present_sequence;return finish(false);}
				const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Object,this->object.base());
				const auto palette=Snapshot::ReadIndexedPalette(latest->indexed_source_epoch);if(!palette)return finish(false);
				Snapshot::PartPaletteContext context;context.source_epoch=palette->source_epoch;context.draw_mode=Snapshot::IndexedDrawMode::Normal;const auto lut=Scene::ResolveIndexedPalette(*palette,context);OriginalNeed(bool(lut),"lighthouse LUT rejected");
				size_t facets=0;std::shared_ptr<const Scene::IndexedCoverage> coverage;const auto *model=this->catalog->State("object-1/0");OriginalNeed(model!=nullptr,"catalog lighthouse missing");
				std::vector<std::pair<const Picking::InspectionFacet *,size_t>> body;
				for(const auto &facet:frame.ObjectFacets())if(facet.render_key==key) {
					OriginalNeed(facet.key==key && facet.coverage,"native lighthouse body lacks committed indexed coverage");const bool same=facet.coverage==coverage;coverage=facet.coverage;++facets;
					if(!same)OriginalNeed(coverage->indices.bytes==this->catalog->indices.bytes && coverage->indices.width==this->catalog->indices.width && coverage->indices.height==this->catalog->indices.height && coverage->indices.format==this->catalog->indices.format && coverage->lut.rgba==lut.Value().rgba && coverage->lut.source_epoch==latest->indexed_source_epoch && coverage->lut.palette_revision==palette->palette_revision && coverage->lut.remap_revision==0 && coverage->opacity==1 && coverage->alpha_cutoff==0,"native lighthouse source plane/palette differs");
					const auto &shape=model->body;const size_t face=body.size();bool mapped=3*face+2<shape.indices.size();
					for(unsigned c=0;c<3 && mapped;++c)mapped=facet.uv0[c]==shape.vertices[shape.indices[3*face+c]].uv;
					OriginalNeed(mapped,"lighthouse triangle UV differs from the catalog");body.emplace_back(&facet,face);
				}
				const auto expected=model->body.indices.size()/3;const auto quality=latest->presentation->voxel_detail;const unsigned lod=0; // The catalog has one shape for every distance.
				OriginalNeed(facets==expected && coverage,"native lighthouse closed body facet count differs: facets="+std::to_string(facets)+" expected="+std::to_string(expected)+" quality="+std::to_string(quality)+" lod="+std::to_string(lod));
				World3DVisualCapture capture;OriginalNeed(driver.world3d_runtime_owner->CaptureVisual(capture,error),error);OriginalNeed(capture.generation==frame.generation && capture.present_sequence==witness.present_sequence,"lighthouse capture lacks matching successful present");
				OriginalNeed(capture.ids.width==frame.extent.drawable_width && capture.ids.height==frame.extent.drawable_height && capture.colour.size()==capture.depth.size()*4 && capture.ids.rgba.size()==capture.colour.size() && capture.depth.size()==size_t(capture.ids.width)*capture.ids.height,"lighthouse capture dimensions differ");
				size_t pixels=0;bool picked=false;
				for(uint32_t y=0;y<capture.ids.height;++y)for(uint32_t x=0;x<capture.ids.width;++x) {
					const size_t i=size_t(y)*capture.ids.width+x;const auto *rgb=capture.ids.rgba.data()+4*i;const auto id=capture.ids.table.Decode({rgb[0],rgb[1],rgb[2]});if(!id || id->object!=key)continue;
					OriginalNeed(id->layer==Scene::RenderLayer::OpaqueObjects && capture.depth.at(i)>0 && capture.depth.at(i)<1,"lighthouse semantic/depth missing");++pixels;
					if(!picked){this->picked={int(x),int(y)};const auto hit=runtime.PickScene(this->picked,frame.extent,_screen.width,_screen.height,frame.generation,latest);picked=hit && hit->key==key;}
				}
				OriginalNeed(pixels>0 && picked,"native lighthouse body not rendered/pickable");this->Unchanged(interactive);
				const auto canvas=Backend::GuiCanvasCoordinates(frame.extent,_screen.width,_screen.height);OriginalNeed(bool(canvas),"lighthouse GUI canvas missing");
				const auto device=Backend::ToDrawableRect(frame.viewport,frame.extent);const Backend::SurfaceExtent local{uint32_t(frame.viewport.width),uint32_t(frame.viewport.height),uint32_t(device.width),uint32_t(device.height)};
				size_t samples=0;std::set<uint8_t> indices;std::set<std::array<uint8_t,3>> colours;
				for(uint32_t y=2;y+2<capture.ids.height;y+=4)for(uint32_t x=2;x+2<capture.ids.width;x+=4) {
					const size_t offset=size_t(y)*capture.ids.width+x;const auto *rgb=capture.ids.rgba.data()+4*offset;const auto id=capture.ids.table.Decode({rgb[0],rgb[1],rgb[2]});if(!id || id->object!=key)continue;
					const Backend::DrawablePoint pixel{int(x),int(y)};const auto logical=Backend::ToLogical(pixel,frame.extent);const auto gui=Backend::ToDrawable(logical,*canvas);if(FindWindowFromPt(gui.x,gui.y)!=GetMainWindow())continue;
					const auto ray=ScreenPointToRay(frame.camera,{logical.x-frame.viewport.left,logical.y-frame.viewport.top},local);OriginalNeed(bool(ray),"lighthouse sample ray rejected");
					std::optional<Picking::TriangleRayHit> nearest;const Picking::InspectionFacet *triangle=nullptr;size_t patch=0;
					for(const auto &[facet,mapped]:body){const auto hit=Picking::RayTriangle(*ray,facet->positions[0],facet->positions[1],facet->positions[2]);if(hit && (!nearest || hit->distance<nearest->distance)){nearest=hit;triangle=facet;patch=mapped;}}
					if(!nearest || std::ranges::any_of(nearest->barycentric,[](double value){return value<.04;}))continue;
					std::array<float,2> uv{};for(unsigned axis=0;axis<2;++axis)for(unsigned c=0;c<3;++c)uv[axis]+=float(nearest->barycentric[c]*triangle->uv0[c][axis]);
					const auto hit=runtime.PickScene(pixel,frame.extent,_screen.width,_screen.height,frame.generation,latest);OriginalNeed(hit && hit->key==key && std::hypot(hit->point.x-nearest->point.x,hit->point.y-nearest->point.y,hit->point.z-nearest->point.z)<1e-4,"lighthouse exact triangle pick differs");
					const double point[]{nearest->point.x,nearest->point.y,nearest->point.z,1};std::array<double,4> clip{};for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c)clip[r]+=frame.camera.view_projection.values[c*4+r]*point[c];OriginalNeed(clip[3]>0,"lighthouse sample behind camera");
					const double depth=capture.reverse_depth?1-clip[2]/clip[3]:clip[2]/clip[3];OriginalNeed(std::abs(capture.depth[offset]-depth)<2e-5,"lighthouse D32 differs from exact triangle");
					const auto ix=std::min(coverage->indices.width-1,uint32_t(uv[0]*coverage->indices.width)),iy=std::min(coverage->indices.height-1,uint32_t(uv[1]*coverage->indices.height));const auto index=coverage->indices.bytes[size_t(iy)*coverage->indices.width+ix];OriginalNeed(coverage->lut.rgba[4*index+3]==255,"lighthouse sampled transparent source");indices.insert(index);
					const auto *colour=capture.colour.data()+4*offset;colours.insert({colour[0],colour[1],colour[2]});this->sampled_patches.insert(std::to_string(patch));++samples;
				}
				OriginalNeed(samples>=4 && indices.size()>=2 && colours.size()>=2,"lighthouse RGB/index sample variation missing");
				if([[NSBundle.mainBundle objectForInfoDictionaryKey:@"World3DDiagnosticNoTrees"] boolValue])OriginalNeed(stats.tree_instances==0 && stats.component_builds[3]==0 && stats.component_uploads[3]==0,"no-tree bundle submitted or prepared native trees");
				World3DResourceCounts counts{};OriginalNeed(driver.world3d_runtime_owner->GetResourceCounts(counts,error),error);const auto textures=driver.world3d_runtime_owner->NativeTextureCount();OriginalNeed(textures && textures.Value()==19 && counts.generation==frame.generation,"lighthouse native texture/generation baseline differs");
				const auto resources=[](const World3DResourceCounts &v){return std::array{v.generation,v.meshes,v.materials,v.objects,v.instance_batches};};
				if(this->pose==3) {
					std::vector<std::pair<RenderObjectKey,size_t>> proxies;for(const auto &p:runtime.InspectionProxies())proxies.emplace_back(p.actor.key,p.actor.geometry?p.actor.geometry->indices.size():0);
					std::set<RenderObjectKey> terrain;for(const auto &mesh:frame.meshes)for(const auto &face:mesh->faces)terrain.insert(face.owner);for(const auto &part:frame.indexed_terrain)for(const auto &face:part.mesh->faces)terrain.insert(face.owner);
					std::printf("W44-009 lighthouse resources reload=%u meshes=%llu materials=%llu objects=%llu batches=%llu renderBatches=%zu proxyCount=%zu\n",this->reloads,(unsigned long long)counts.meshes,(unsigned long long)counts.materials,(unsigned long long)counts.objects,(unsigned long long)counts.instance_batches,size_t(stats.render_batches),proxies.size());
					if(this->reloads){const auto &b=*this->resource_baseline;std::printf("W44-009 lighthouse resource baseline meshes=%llu materials=%llu objects=%llu batches=%llu sameVP=%u sameProxies=%u sameTerrain=%u\n",(unsigned long long)b.meshes,(unsigned long long)b.materials,(unsigned long long)b.objects,(unsigned long long)b.instance_batches,unsigned(this->baseline_projection->values==frame.camera.view_projection.values),unsigned(proxies==this->baseline_proxies),unsigned(terrain==this->baseline_terrain));std::fflush(stdout);
						OriginalNeed(this->baseline_projection->values==frame.camera.view_projection.values && proxies==this->baseline_proxies,"lighthouse post-reload view/body differs");
						// Reload reconstructs admission bands. Compare two cold scenes at this
						// view, not the history-dependent population after the four-yaw tour.
						if(this->reloads>1)OriginalNeed(terrain==this->baseline_terrain && stats.render_batches==this->baseline_batches && resources(b)==resources(counts),"lighthouse equal-population resources changed after reload");
					}
					if(this->reloads<2){this->resource_baseline=counts;this->baseline_projection=frame.camera.view_projection;this->baseline_proxies=std::move(proxies);this->baseline_terrain=std::move(terrain);this->baseline_batches=stats.render_batches;}
				}
				OriginalCapture(driver,("lighthouse-runtime-yaw-"+std::to_string(90*this->pose)+"-reload-"+std::to_string(this->reloads)+".png").c_str());
				std::printf("W44-009 lighthouse samples=%zu sourceIndices=%zu RGBs=%zu sampledPatches=%zu textures=2 triangleD32Pick=exact\n",samples,indices.size(),colours.size(),this->sampled_patches.size());std::fflush(stdout);
				std::printf("W44-009 native lighthouse yaw=%u reload=%u quality=%u lod=%u facets=%zu pixels=%zu mapMoneySimulationRNG=unchanged callbackInteractiveRNG=unchanged\n",90*this->pose,this->reloads,unsigned(quality),unsigned(lod),facets,pixels);std::fflush(stdout);
				if(this->reloads) {
					OriginalNeed(this->sampled_patches.size()>=5,"lighthouse source patches not all sampled across yaws");
					OriginalNeed(this->retained->indices.bytes==this->retained_value.indices.bytes && this->retained->lut.rgba==this->retained_value.lut.rgba && this->retained->lut.source_epoch==this->retained_value.lut.source_epoch,"lighthouse reload mutated retained coverage");if(this->reloads==2)return finish(true);
				}
				if(++this->pose<4)this->phase=1;
				else {
					this->pose=3;this->retained=coverage;this->retained_value=*coverage;this->old_frame=frame;GfxLoadSprites();OriginalNeed(!runtime.ReadyForPresent() && !Snapshot::ReadIndexedPalette(latest->indexed_source_epoch),"lighthouse stale presentation/palette survived reload");
					const auto next=Snapshot::PublishAfterGameTick();OriginalNeed(next && next->world_epoch==latest->world_epoch && next->indexed_source_epoch!=latest->indexed_source_epoch && !runtime.MatchesSource(*next),"lighthouse source reload not invalidated");
					OriginalNeed(!runtime.PickScene(this->picked,this->old_frame.extent,_screen.width,_screen.height,this->old_frame.generation,next),"lighthouse stale pick survived reload");this->Unchanged(interactive);++this->reloads;this->drained=false;
				}
			}
		}
		this->present=witness.present_sequence;return finish(false);
	}
};
}
