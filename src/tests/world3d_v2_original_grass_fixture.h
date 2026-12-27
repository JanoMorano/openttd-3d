/* OpenTTD-3D, GNU GPL version 2. Bounded native grass binding, no physical focus. */
#include "../gfxinit.h"
#include "../world3d/coordinate.h"
#include "../world3d/content/catalog_pack.h"
#include "../clear_map.h"
#include "../video/cocoa/world3d_opengfx_atlas.h"
#include "../video/cocoa/world3d_landscape_runtime.h"
#include "../video/cocoa/world3d_runtime_owner.h"
#include <set>
namespace {
/** The packaged catalog, whose pictures the world wears. */
[[maybe_unused]] std::shared_ptr<const World3D::Content::CatalogPack> OriginalCatalogPack(const World3D::PackageRootResolver &package) {
	std::string error;std::filesystem::path path;OriginalNeed(package.Resolve("Resources/World3D/catalog.pack",path,error),error);
	std::ifstream file(path,std::ios::binary);const std::string bytes{std::istreambuf_iterator<char>(file),{}};
	const auto pack=World3D::Content::ReadCatalogPack(bytes);OriginalNeed(bool(pack),"packaged catalog rejected");return pack.Value();
}
struct OriginalGrassRuntimeProbe {
	unsigned phase=0,pose=0,reloads=0,captures=0;
	bool yaw_complete=false,drained=false;
	uint64_t present=0;
	struct Baseline {
		World3DResourceCounts resources;
		World3D::CameraState desired,shown;
		World3D::CameraMatrices camera;
	};
	std::array<std::optional<Baseline>,4> baselines;
	World3D::Snapshot::TerrainRecord target;
	World3D::OpenGfxAtlas atlas;
	std::shared_ptr<const World3D::Content::CatalogPack> catalog;
	std::vector<uint64_t> map;
	Money money{};
	std::array<uint32_t,2> random{};
	World3D::Picking::TerrainInspectionFrame old_frame;
	std::shared_ptr<const World3D::Scene::IndexedCoverage> old_coverage;
	World3D::Scene::IndexedCoverage old_value;
	World3D::Backend::DrawablePoint picked{};
	static auto CameraValues(const World3D::CameraState &c)
	{
		return std::array<float,9>{c.target.x,c.target.y,c.target.z,c.yaw,c.pitch,c.distance,c.fov,c.near_plane,c.far_plane};
	}
	static void PrintCamera(const char *name,const World3D::CameraState &c)
	{
		std::printf("W44-008 grass camera=%s target=(%.9g,%.9g,%.9g) yaw=%.9g pitch=%.9g distance=%.9g fov=%.9g near=%.9g far=%.9g mode=%u\n",name,c.target.x,c.target.y,c.target.z,c.yaw,c.pitch,c.distance,c.fov,c.near_plane,c.far_plane,unsigned(c.mode));
	}

	void Unchanged() const
	{
		OriginalNeed(OriginalMapWords()==this->map && Company::Get(_local_company)->money==this->money &&
			this->random==std::array<uint32_t,2>{_random.state[0],_random.state[1]},"grass observation/reload changed native map, money or RNG");
	}

	void Select(const World3D::Snapshot::WorldSnapshot &root)
	{
		using namespace World3D;
		bool found=false;double nearest=1e30;
		for(const auto &[key,chunk]:*root.chunks)if(chunk.terrain)for(const auto &tile:*chunk.terrain) {
			if(tile.x<4 || tile.y<4 || tile.x+4>=root.width || tile.y+4>=root.height || tile.tile_class!=Snapshot::TileClass::Clear ||
				tile.ground!=Snapshot::GroundClass::Grass || tile.density!=3 || tile.snow || tile.slope)continue;
			bool clear=true;
			for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x) {
				const auto native=TileXY(tile.x+x,tile.y+y);
				clear&=IsTileType(native,TileType::Clear) && GetClearGround(native)==ClearGround::Grass && GetClearDensity(native)==3 && !IsSnowTile(native);
			}
			const double distance=std::hypot(double(tile.x)-root.width*.5,double(tile.y)-root.height*.5);
			if(clear && distance<nearest){this->target=tile;nearest=distance;found=true;}
		}
		OriginalNeed(found,"64x64 save has no unobstructed full flat grass fixture");
		OriginalNeed(Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,TileXY(this->target.x,this->target.y).base())==this->target.key,"grass target lacks native source identity");
	}

	void Verify(VideoDriver_Cocoa &driver,const World3DRuntimeFrameWitness &witness)
	{
		using namespace World3D;
		auto &runtime=*driver.world3d_landscape_runtime;const auto &frame=runtime.InspectionFrame();
		/* The enforced 64x64 fixture has at most16 chunks, so the runtime's
		 * 256-batch budget submits span1 leaves with this native chunk owner. */
		const auto target_chunk=Landscape::AssembleLandscapeChunk(frame.source,{this->target.x/16,this->target.y/16});
		OriginalNeed(bool(target_chunk),"grass semantic owner chunk input missing");
		OriginalNeed(frame.source->grass_source && frame.source->grass_source->origin_bytes && !frame.source->grass_source->origin_bytes->empty(),"native grass source bytes missing");
		const auto admitted=AdmitGrassAtlas(this->atlas,*frame.source->grass_source,frame.source->indexed_source_epoch);
		OriginalNeed(bool(admitted),"actual native grass source does not admit pinned atlas");
		const auto sample=Snapshot::ReadIndexedPalette(frame.source->indexed_source_epoch);OriginalNeed(bool(sample),"native grass palette unavailable");
		Snapshot::PartPaletteContext context;context.source_epoch=sample->source_epoch;context.draw_mode=Snapshot::IndexedDrawMode::Normal;
		const auto expected_lut=Scene::ResolveIndexedPalette(*sample,context);OriginalNeed(bool(expected_lut),"native grass LUT resolution failed");
		std::vector<std::array<Landscape::TerrainVertex,3>> triangles;
		std::shared_ptr<const Scene::IndexedCoverage> coverage;
		for(const auto &part:frame.indexed_terrain) {
			OriginalNeed(part.mesh && part.coverage,"presented indexed terrain has no owned mesh/coverage");
			if(std::ranges::any_of(part.mesh->faces,[&](const auto &f){return f.owner==this->target.key;}))
				OriginalNeed(std::ranges::all_of(part.mesh->faces,[&](const auto &f){return f.x/16==this->target.x/16 && f.y/16==this->target.y/16;}),"grass semantic fixture expected a span1 submitted mesh");
			for(size_t face=0;face<part.mesh->faces.size();++face)if(part.mesh->faces[face].owner==this->target.key) {
				const auto &f=part.mesh->faces[face];OriginalNeed(!f.wall && f.role==Landscape::SurfaceRole::Ground,"grass material includes non-top surface");
				std::array<Landscape::TerrainVertex,3> triangle;
				for(unsigned c=0;c<3;++c) {
					const auto v=part.mesh->vertices.at(part.mesh->indices.at(face*3+c));triangle[c]=v;
					OriginalNeed(v.position.x>=this->target.x && v.position.x<=this->target.x+1 && v.position.z>=this->target.y && v.position.z<=this->target.y+1 && v.position.y==this->target.base_height*World3D::Coordinate::HEIGHT_SCALE && v.normal==(511u<<10),"grass geometry differs from native flat top");
					OriginalNeed(v.tint==std::array<uint8_t,4>{255,255,255,255},"unhovered grass has unexpected vertex tint");
					const auto *picture=this->catalog->State("terrain-1-"+std::to_string(frame.source->presentation->climate)+"/0");
					OriginalNeed(picture!=nullptr,"grass picture missing");const auto &body=picture->body;const float x=v.position.x-this->target.x,z=v.position.z-this->target.y;bool drawn=false;
					/* Terrain may be cut along the halves of the picture; each corner still carries the point drawn there. */
					for(size_t half=0;half<body.indices.size();half+=3) {
						const auto &p=body.vertices[body.indices[half]],&q=body.vertices[body.indices[half+1]],&r=body.vertices[body.indices[half+2]];
						const float d=(q.position.z-r.position.z)*(p.position.x-r.position.x)+(r.position.x-q.position.x)*(p.position.z-r.position.z);
						const float i=((q.position.z-r.position.z)*(x-r.position.x)+(r.position.x-q.position.x)*(z-r.position.z))/d,j=((r.position.z-p.position.z)*(x-r.position.x)+(p.position.x-r.position.x)*(z-r.position.z))/d,k=1-i-j;
						drawn|=std::min({i,j,k})>=-1e-4f && std::abs(i*p.uv[0]+j*q.uv[0]+k*r.uv[0]-v.uv[0])<1e-5f && std::abs(i*p.uv[1]+j*q.uv[1]+k*r.uv[1]-v.uv[1])<1e-5f;
					}
					OriginalNeed(drawn,"grass UV differs from its catalog picture");
				}
				triangles.push_back(triangle);coverage=part.coverage;
			}
		}
		OriginalNeed(triangles.size()>=2 && coverage,"native grass top has no indexed triangles");
		double area=0;for(const auto &triangle:triangles){const auto a=triangle[0].position,b=triangle[1].position,c=triangle[2].position;area+=std::abs((b.x-a.x)*(c.z-a.z)-(c.x-a.x)*(b.z-a.z))*.5;}
		OriginalNeed(std::abs(area-1)<1e-6,"indexed grass triangles do not cover one native tile");
		const auto &indices=coverage->indices;
		OriginalNeed(indices.width==this->catalog->indices.width && indices.height==this->catalog->indices.height && indices.format==this->catalog->indices.format && indices.bytes==this->catalog->indices.bytes,"presented grass indices differ from the catalog plane");
		OriginalNeed(coverage->lut.source_epoch==expected_lut.Value().source_epoch && coverage->lut.palette_revision==expected_lut.Value().palette_revision && coverage->lut.remap_revision==0 && coverage->lut.rgba==expected_lut.Value().rgba,"presented grass LUT differs from actual native palette");
		OriginalNeed(coverage->opacity==1 && coverage->alpha_cutoff==0,"grass opaque material coverage changed");
		for(const auto &mesh:frame.meshes)for(size_t f=0;f<mesh->faces.size();++f)if(mesh->faces[f].owner==this->target.key && !mesh->faces[f].wall && mesh->faces[f].role==Landscape::SurfaceRole::Ground) {
			bool coplanar=true;for(unsigned c=0;c<3;++c)coplanar&=mesh->vertices.at(mesh->indices.at(3*f+c)).position.y==this->target.base_height*World3D::Coordinate::HEIGHT_SCALE;
			OriginalNeed(!coplanar,"duplicate plain top overlaps indexed grass");
		}
		World3DVisualCapture oracle;std::string error;OriginalNeed(driver.world3d_runtime_owner->CaptureVisual(oracle,error),"grass actual material/coverage capture: "+error);
		OriginalNeed(oracle.generation==frame.generation && oracle.present_sequence==witness.present_sequence && oracle.ids.width==frame.extent.drawable_width && oracle.ids.height==frame.extent.drawable_height && oracle.colour.size()==oracle.depth.size()*4 && oracle.ids.rgba.size()==oracle.colour.size() && oracle.depth.size()==size_t(oracle.ids.width)*oracle.ids.height,"grass capture does not match successful present");
		const auto canvas=Backend::GuiCanvasCoordinates(frame.extent,_screen.width,_screen.height);OriginalNeed(bool(canvas),"grass GUI canvas missing");
		const auto device=Backend::ToDrawableRect(frame.viewport,frame.extent);
		const Backend::SurfaceExtent local{uint32_t(frame.viewport.width),uint32_t(frame.viewport.height),uint32_t(device.width),uint32_t(device.height)};
		size_t samples=0;std::set<uint8_t> source_indices;std::set<std::array<uint8_t,3>> colours;
		const auto enough=[&]{return samples>=16 && source_indices.size()>=2 && colours.size()>=2;};
		for(uint32_t y=1;y+1<oracle.ids.height && !enough();y+=3)for(uint32_t x=1;x+1<oracle.ids.width && !enough();x+=3) {
			const Backend::DrawablePoint pixel{int(x),int(y)};const auto logical=Backend::ToLogical(pixel,frame.extent);const auto gui=Backend::ToDrawable(logical,*canvas);
			if(FindWindowFromPt(gui.x,gui.y)!=GetMainWindow())continue;
			const auto ray=ScreenPointToRay(frame.camera,{logical.x-frame.viewport.left,logical.y-frame.viewport.top},local);if(!ray)continue;
			for(const auto &triangle:triangles) {
				const auto hit=Picking::RayTriangle(*ray,triangle[0].position,triangle[1].position,triangle[2].position);
				if(!hit || std::ranges::any_of(hit->barycentric,[](double b){return b<.08;}))continue;
				std::array<float,2> uv{};for(unsigned axis=0;axis<2;++axis)for(unsigned c=0;c<3;++c)uv[axis]+=float(hit->barycentric[c]*triangle[c].uv[axis]);
				const auto visible=Scene::IndexedCoverageVisible(*coverage,uv);OriginalNeed(visible && visible.Value(),"native full grass interior has no indexed coverage");
				const auto offset=size_t(y)*oracle.ids.width+x;const auto *rgb=oracle.ids.rgba.data()+4*offset;const auto id=oracle.ids.table.Decode({rgb[0],rgb[1],rgb[2]});
				OriginalNeed(id && id->layer==Scene::RenderLayer::Terrain && id->object==target_chunk->Owner(),"actual grass semantic ID differs from submitted native chunk owner");
				const auto pick=runtime.PickScene(pixel,frame.extent,_screen.width,_screen.height,frame.generation,frame.source);
				OriginalNeed(pick && pick->key==this->target.key && std::hypot(pick->point.x-hit->point.x,pick->point.y-hit->point.y,pick->point.z-hit->point.z)<1e-4,"indexed grass exact native picking differs from presented top");
				const double point[]{hit->point.x,hit->point.y,hit->point.z,1};std::array<double,4> clip{};
				for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c)clip[r]+=frame.camera.view_projection.values[c*4+r]*point[c];
				OriginalNeed(clip[3]>0,"grass pixel is behind acknowledged camera");const double depth=oracle.reverse_depth?1-clip[2]/clip[3]:clip[2]/clip[3];
				OriginalNeed(std::abs(oracle.depth[offset]-depth)<2e-5 && std::abs((oracle.reverse_depth?0.:1.)-depth)>2e-5,"grass D32 differs from exact indexed top or admits clear depth");
				const auto ix=std::min(indices.width-1,uint32_t(uv[0]*indices.width)),iy=std::min(indices.height-1,uint32_t(uv[1]*indices.height));source_indices.insert(indices.bytes[size_t(iy)*indices.width+ix]);
				const auto *colour=oracle.colour.data()+4*offset;colours.insert({colour[0],colour[1],colour[2]});this->picked=pixel;++samples;
			}
		}
		OriginalNeed(samples>=4 && source_indices.size()>=2 && colours.size()>=2,"grass actual pixels lack indexed texture variation/depth/pick sample coverage");
		World3DResourceCounts counts{};OriginalNeed(driver.world3d_runtime_owner->GetResourceCounts(counts,error),"grass native counts unavailable: "+error);
		const auto textures=driver.world3d_runtime_owner->NativeTextureCount();OriginalNeed(bool(textures),"grass native texture count unavailable");
		OriginalNeed(textures.Value()==19,"stable native grass scene must own two textures, the catalog atlas and sixteen company palettes; actual="+std::to_string(textures.Value()));
		const auto values=[](const World3DResourceCounts &c){return std::array<uint64_t,5>{c.generation,c.meshes,c.materials,c.objects,c.instance_batches};};
		OriginalNeed(counts.generation==frame.generation,"grass native resource counts have stale generation");
		const float aspect=float(frame.extent.drawable_width)/frame.extent.drawable_height;
		const auto desired=GetStrategyCameraState(aspect),shown=GetStrategyPresentationCamera(aspect);OriginalNeed(desired && shown,"grass baseline camera missing");
		std::printf("W44-008 grass resource-check yaw=%u reload=%u generation=%llu actual=(%llu,%llu,%llu,%llu) textures=%llu\n",this->pose*90,this->reloads,(unsigned long long)counts.generation,(unsigned long long)counts.meshes,(unsigned long long)counts.materials,(unsigned long long)counts.objects,(unsigned long long)counts.instance_batches,(unsigned long long)textures.Value());
		PrintCamera("actual-desired",*desired);PrintCamera("actual-shown",*shown);
		if(this->baselines[this->pose]) {
			const auto &baseline=*this->baselines[this->pose];const auto &b=baseline.resources;
			const bool same_matrix=frame.camera.view_projection.values==baseline.camera.view_projection.values;
			std::printf("W44-008 grass resource-baseline generation=%llu expected=(%llu,%llu,%llu,%llu) exactVP=%u\n",(unsigned long long)b.generation,(unsigned long long)b.meshes,(unsigned long long)b.materials,(unsigned long long)b.objects,(unsigned long long)b.instance_batches,unsigned(same_matrix));
			PrintCamera("baseline-desired",baseline.desired);PrintCamera("baseline-shown",baseline.shown);
			for(size_t i=0;i<frame.camera.view_projection.values.size();++i)if(frame.camera.view_projection.values[i]!=baseline.camera.view_projection.values[i])std::printf("W44-008 grass VP[%zu] expected=%.17g actual=%.17g\n",i,double(baseline.camera.view_projection.values[i]),double(frame.camera.view_projection.values[i]));
			std::fflush(stdout);
			OriginalNeed(CameraValues(*desired)==CameraValues(baseline.desired) && desired->mode==baseline.desired.mode && CameraValues(*shown)==CameraValues(baseline.shown) && shown->mode==baseline.shown.mode && same_matrix,"grass same-yaw camera differs from baseline");
			// The scene remembers models of vehicle states seen before; the first rebuild drops those out of use. Nothing may ever grow.
			if(this->reloads==1 && counts.meshes<b.meshes)this->baselines[this->pose]->resources.meshes=counts.meshes;
			OriginalNeed(values(counts)==values(b),"grass same-yaw native resource baseline changed after return/reload");
		} else this->baselines[this->pose]=Baseline{counts,*desired,*shown,frame.camera};
		this->Unchanged();const auto name="grass-runtime-capture-"+std::to_string(this->captures++)+"-reload-"+std::to_string(this->reloads)+"-yaw-"+std::to_string(this->pose*90)+".png";OriginalCapture(driver,name.c_str());
		std::printf("W44-008 grass map=64x64 tile=%u phase=%u yaw=%u reload=%u samples=%zu sourceIndices=%zu colours=%zu sourceEpoch=%llu presents=%llu textures=%llu meshes=%llu materials=%llu objects=%llu instances=%llu nativeMapMoneyRNG=unchanged physicalHover=NOT_VERIFIED exactColourTransfer=SEPARATE_COMPONENT\n",this->target.key.authoritative_id,this->phase,this->pose*90,this->reloads,samples,source_indices.size(),colours.size(),(unsigned long long)frame.source->indexed_source_epoch,(unsigned long long)witness.present_sequence,(unsigned long long)textures.Value(),(unsigned long long)counts.meshes,(unsigned long long)counts.materials,(unsigned long long)counts.objects,(unsigned long long)counts.instance_batches);std::fflush(stdout);
		this->old_frame=frame;this->old_coverage=coverage;this->old_value=*coverage;
	}

	bool Tick(VideoDriver_Cocoa &driver)
	{
		using namespace World3D;
		if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		OriginalNeed(Map::SizeX()==64 && Map::SizeY()==64,"grass witness requires an approved 64x64 save");
		OriginalNeed(Company::IsValidID(_local_company),"grass native local company missing");AutoRestoreBackup company(_current_company,_local_company);
		_cursor.in_window=false;_cursor.pos={0,0};
		if(const auto viewport=GetNativeStrategyViewport()) {
			/* The production animator has no snap epsilon. Exercise its existing
			 * unsmoothed setting for deterministic exact camera/resource comparisons. */
			AutoRestoreBackup smoothing(_settings_client.gui.world3d_camera_smoothing,false);
			auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;OriginalNeed(AdvanceStrategyNavigation(.05,false,focus,*viewport)>0,"grass camera clock rejected");MarkWholeScreenDirty();
		}
		auto &runtime=*driver.world3d_landscape_runtime;
		World3DRuntimeFrameWitness witness{};std::string error;OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);
		if(witness.present_sequence<=this->present+1)return false;
		if(this->phase==0) {
			_settings_client.gui.world3d_clouds=false; // Clouds come and go; the test counts native resources.
			CloseNonVitalWindows();ResetObjectToPlace();OriginalNeed(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"grass native pause failed");
			const auto root=Snapshot::PublishAfterGameTick();OriginalNeed(root && root->chunks,"grass paused native snapshot missing");this->Select(*root);
			PackageRootResolver package;OriginalNeed(PackageRootResolver::FromExecutable(NSBundle.mainBundle.executablePath.fileSystemRepresentation,package,error),error);
			const auto loaded=LoadOpenGfxAtlas(package);OriginalNeed(bool(loaded),"packaged native grass atlas unavailable");this->atlas=loaded.Value();this->catalog=OriginalCatalogPack(package);
			this->map=OriginalMapWords();this->money=Company::Get(_local_company)->money;this->random={_random.state[0],_random.state[1]};this->phase=1;
		} else {
			const auto &frame=runtime.InspectionFrame();const auto latest=Snapshot::LatestTickSnapshot();if(!latest || frame.source!=latest || !runtime.ReadyForPresent())return false;
			const auto stats=runtime.Statistics();if(!stats.render_batches || stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
			if(this->phase==1) {
				const float x=this->target.x,y=this->target.y,h=this->target.base_height*World3D::Coordinate::HEIGHT_SCALE;
				const float aspect=float(frame.extent.drawable_width)/frame.extent.drawable_height;
				const auto viewport=GetNativeStrategyViewport();const auto camera=GetStrategyCameraState(aspect);OriginalNeed(viewport && camera,"grass rotation camera missing");
				const Backend::LogicalPoint anchor{viewport->logical.left+viewport->logical.width*.5,viewport->logical.top+viewport->logical.height*.5};
				OriginalNeed(HandleStrategyPointer(StrategyPointerAction::RotateBegin,anchor,*viewport,{Backend::PointerConsumer::World}),"grass rotate begin rejected");
				OriginalNeed(HandleStrategyPointer(StrategyPointerAction::Drag,{anchor.x-4*(this->pose*90.f-camera->yaw),anchor.y-4*(55-camera->pitch)},*viewport,{Backend::PointerConsumer::World}),"grass rotate rejected");
				HandleStrategyPointer(StrategyPointerAction::End,anchor,*viewport,{Backend::PointerConsumer::World});
				/* Bounds fitting depends on orientation: frame the requested yaw, not
				 * the preceding pose (which gave a different distance on yaw0 return). */
				OriginalNeed(CenterOnSelectionBounds({{x-1,h,y-1},{x+2,h+.25f,y+2}},aspect),"grass camera framing rejected");this->drained=false;this->phase=2;MarkWholeScreenDirty();
			} else {
				const float aspect=float(frame.extent.drawable_width)/frame.extent.drawable_height;const auto wanted=GetStrategyCameraState(aspect),shown=GetStrategyPresentationCamera(aspect);
				if(!wanted || !shown || CameraValues(*wanted)!=CameraValues(*shown) || wanted->mode!=shown->mode)return false;
				OriginalNeed(std::abs(std::remainder(wanted->yaw-this->pose*90.f,360.f))<.01f && std::abs(wanted->pitch-55)<.01f,"grass requested yaw/pitch differs from fixture pose");
				const auto viewport=GetNativeStrategyViewport();const auto current=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;if(!current || current->matrices.view_projection.values!=frame.camera.view_projection.values)return false;
				const auto palette=Snapshot::ReadIndexedPalette(latest->indexed_source_epoch);if(!palette)return false;
				for(const auto &part:frame.indexed_terrain)if(part.coverage && part.coverage->lut.palette_revision!=palette->palette_revision)return false;
				/* Complete submitted work, then let ordinary scene updates collect retirement
				 * before comparing live resources at the next successful presents. */
				if(!this->drained){OriginalNeed(bool(driver.world3d_runtime_owner->WaitIdle()),"grass native fence drain failed");this->drained=true;this->present=witness.present_sequence;return false;}
				if(this->phase==3) {
					OriginalNeed(frame.source->indexed_source_epoch!=this->old_frame.source->indexed_source_epoch && frame.source->world_epoch==this->old_frame.source->world_epoch,"new grass present did not replace source within same world");
					OriginalNeed(this->old_coverage->indices.bytes==this->old_value.indices.bytes && this->old_coverage->lut.rgba==this->old_value.lut.rgba && this->old_coverage->lut.source_epoch==this->old_value.lut.source_epoch && this->old_coverage->lut.palette_revision==this->old_value.lut.palette_revision,"reload mutated retained old coverage");
				}
				this->Verify(driver,witness);
				if(!this->yaw_complete) {
					if(++this->pose==4){this->yaw_complete=true;this->pose=0;}
					this->phase=1;
				} else if(this->reloads==10) {
					OriginalNeed(this->pose==0 && std::ranges::all_of(this->baselines,[](const auto &b){return b.has_value();}),"grass four-yaw/reload coverage incomplete");
					std::printf("W44-008 grass runtime yaws=4 replacements=10 finalYaw=0 stableNativeTextures=2 sameYawResourceBaselines=1 physicalHover=NOT_VERIFIED\n");std::fflush(stdout);return true;
				} else {
					GfxLoadSprites();OriginalNeed(!runtime.ReadyForPresent(),"grass runtime remained presentable after native sprite reload");
					OriginalNeed(!Snapshot::ReadIndexedPalette(this->old_frame.source->indexed_source_epoch),"old native palette survived sprite reload");
					const auto reloaded=Snapshot::PublishAfterGameTick();OriginalNeed(reloaded && reloaded->world_epoch==this->old_frame.source->world_epoch && reloaded->indexed_source_epoch!=this->old_frame.source->indexed_source_epoch,"sprite reload did not replace same-world grass source epoch");
					OriginalNeed(!runtime.MatchesSource(*reloaded),"old grass runtime admitted replacement source");
					OriginalNeed(!runtime.PickScene(this->picked,this->old_frame.extent,_screen.width,_screen.height,this->old_frame.generation,reloaded),"old indexed frame picked after source reload");
					this->Unchanged();++this->reloads;this->drained=false;this->phase=3;
				}
			}
		}
		this->present=witness.present_sequence;return false;
	}
};
}
