/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "world3d_ogre_instanced_hlms.h"
#include "OgreRenderable.h"
#include "OgreRenderQueue.h"
#include "CommandBuffer/OgreCommandBuffer.h"
#include "CommandBuffer/OgreCbShaderBuffer.h"
#include "CommandBuffer/OgreCbTexture.h"
#include "OgreHlmsListener.h"
#include "OgreHlmsManager.h"
#include "OgreHlmsSamplerblock.h"
#include "Vao/OgreReadOnlyBufferPacked.h"
#include "Vao/OgreVaoManager.h"
#include <unordered_map>
#include "OgreCamera.h"
#include "OgreSceneManager.h"
#include "../../world3d/frontend/cloud_presenter.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <deque>
#include <cstring>

using namespace Ogre;
namespace {
#if defined(_WIN32)
/* Direct3D counts buffers and textures together and binds every texture to the
 * vertex shader too, so the stream needs a slot that no texture ever takes. */
constexpr uint16 STREAM_SLOT = 31;
#else
constexpr uint16 STREAM_SLOT = 1;
#endif
class IndexedTextureListener final : public HlmsListener {
public:
	/* Where the camera is and how far the sky has moved. */
	World3DOgreInstancedHlms::Surroundings light;
	enum class Pass { World, Sun, Mirror } pass = Pass::World;
	/** The picture itself is not read while it is drawn. */
	bool Shadows() const { return this->light.shadow && this->pass != Pass::Sun; }
	bool Mirror() const { return this->light.image && this->pass == Pass::World; }
	void preparePassHash(const CompositorShadowNode *, bool caster, bool, SceneManager *scene, Hlms *hlms) override
	{
		const auto *camera = scene->getCamerasInProgress().renderingCamera;
		this->pass = caster || !camera ? Pass::World : camera == this->light.sun ? Pass::Sun : camera == this->light.mirror ? Pass::Mirror : Pass::World;
		if (this->pass == Pass::Sun) hlms->_setProperty("w3d_pass_sun", 1);
		if (this->pass == Pass::Mirror) hlms->_setProperty("w3d_pass_mirror", 1);
		if (this->Shadows()) hlms->_setProperty("w3d_shadow_taps", this->light.soft ? 4 : 3);
		if (this->Mirror()) hlms->_setProperty("w3d_mirror", 1);
	}
	uint32 getPassBufferSize(const CompositorShadowNode *, bool, bool, SceneManager *) const override { return 40 * sizeof(float); }
	float *preparePassBuffer(const CompositorShadowNode *, bool, bool, SceneManager *scene, float *out) override
	{
		const auto *camera = scene->getCamerasInProgress().renderingCamera;
		const Vector3 eye = camera ? camera->getDerivedPosition() : Vector3::ZERO;
		const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
		const auto drift = World3D::Frontend::SkyDrift(seconds);
		*out++ = eye.x; *out++ = eye.y; *out++ = eye.z; *out++ = float(std::fmod(seconds, 3600.));
		*out++ = float(drift[0]); *out++ = float(drift[1]); *out++ = this->light.level; *out++ = this->light.texel;
		out = std::copy(this->light.sun_rows.begin(), this->light.sun_rows.end(), out);
		out = std::copy(this->light.screen.begin(), this->light.screen.end(), out);
		const float size = this->light.shadow ? float(this->light.shadow->getWidth()) : 1;
		*out++ = size; *out++ = 1 / size; *out++ = 0; *out++ = 0;
		return out;
	}
	uint16 getNumExtraPassTextures(const HlmsPropertyVec &, bool) const override { return 4; }
	void propertiesMergedPreGenerationStep(Hlms *hlms, const HlmsCache &, const HlmsPropertyVec &,
		const PiecesMap [NumShaderTypes], const HlmsPropertyVec &properties, const QueuedRenderable &) override
	{
		if (!Hlms::getProperty(properties,"world3d_indexed")) return;
		const int32 end = Hlms::getProperty(properties,PbsProperty::Set0TextureSlotEnd);
		hlms->_setTextureReg(PixelShader,"w3dIndexTexture",end-4);
		hlms->_setTextureReg(PixelShader,"w3dPaletteTexture",end-3);
		hlms->_setTextureReg(PixelShader,"w3dShadowTexture",end-2);
		hlms->_setTextureReg(PixelShader,"w3dMirrorTexture",end-1);
	}
};
}
struct World3DOgreInstancedHlms::Batch {
	std::vector<World3D::Scene::PackedInstance> data;
	size_t bound = 0; ///< Renderables that still use this batch.
};
struct World3DOgreInstancedHlms::Impl {
	struct GpuRecord { World3D::Scene::PackedInstance instance; std::array<uint32_t,4> material_index; };
	static_assert(sizeof(GpuRecord) == 112);
	struct Stream { ReadOnlyBufferPacked *buffer = nullptr; GpuRecord *mapped = nullptr; size_t written = 0; uint32 base = 0; size_t capacity = 0; };
	static constexpr size_t MAX_STREAM_INSTANCES = 16384; ///< A fuller submission window continues in the next stream.
	/** Submission windows of one frame. They belong to the frame, not to the batch that happened to open them. */
	std::deque<Stream> streams;
	size_t next_stream = 0;
	size_t instances = 0; ///< Instances of all batches together.
	Stream *active = nullptr;
	struct Binding { Batch *batch; size_t index; };
	std::unordered_map<Renderable *, Binding> bindings;
	struct IndexedTextures { TextureGpu *index; TextureGpu *palette; };
	std::unordered_map<const HlmsDatablock *, IndexedTextures> indexed_materials;
	std::unordered_map<const HlmsDatablock *, Sky> skies;
	IndexedTextureListener listener;
	const HlmsSamplerblock *sampler = nullptr;
	const HlmsSamplerblock *smooth = nullptr; ///< For 32-bit pictures: less detail with the distance.
	std::vector<Batch *> batches;
	const HlmsDatablock *material = nullptr;
};
World3DOgreInstancedHlms::World3DOgreInstancedHlms(Archive *data, ArchiveVec *libraries) : HlmsPbs(data,libraries), impl(std::make_unique<Impl>())
{
	this->setListener(&this->impl->listener);
}
World3DOgreInstancedHlms::~World3DOgreInstancedHlms()
{
	while (!this->impl->batches.empty()) this->DestroyBatch(this->impl->batches.back());
	if (this->impl->sampler) this->mHlmsManager->destroySamplerblock(this->impl->sampler);
	if (this->impl->smooth) this->mHlmsManager->destroySamplerblock(this->impl->smooth);
	this->setListener(nullptr);
}
void World3DOgreInstancedHlms::ReleaseStreams()
{
	for (auto &stream : this->impl->streams) {
		if (stream.buffer == nullptr) continue;
		if (stream.buffer->getMappingState() != MS_UNMAPPED) stream.buffer->unmap(UO_UNMAP_ALL);
		this->mVaoManager->destroyReadOnlyBuffer(stream.buffer);
	}
	this->impl->streams.clear();
	this->impl->next_stream = 0;
}
World3DOgreInstancedHlms::Batch *World3DOgreInstancedHlms::CreateBatch(const std::vector<World3D::Scene::PackedInstance> &data)
{
	auto batch = std::make_unique<Batch>(); batch->data = data;
	this->impl->batches.push_back(batch.get()); this->impl->instances += data.size();
	return batch.release();
}
void World3DOgreInstancedHlms::DestroyBatch(Batch *batch)
{
	if (batch->bound != 0) std::erase_if(this->impl->bindings,[batch](const auto &entry) { return entry.second.batch == batch; });
	this->impl->instances -= batch->data.size();
	std::erase(this->impl->batches,batch); delete batch;
}
void World3DOgreInstancedHlms::Bind(Renderable *renderable, Batch *batch, size_t index)
{
	this->Unbind(renderable);
	this->impl->bindings[renderable] = {batch,index}; ++batch->bound;
}
void World3DOgreInstancedHlms::Unbind(Renderable *renderable)
{
	const auto it = this->impl->bindings.find(renderable); if (it == this->impl->bindings.end()) return;
	--it->second.batch->bound; this->impl->bindings.erase(it);
}
void World3DOgreInstancedHlms::BindIndexedMaterial(const HlmsDatablock *material, TextureGpu *index, TextureGpu *palette)
{
	if (!this->impl->sampler) {
		HlmsSamplerblock sampler;
		sampler.mMinFilter = sampler.mMagFilter = FO_POINT;
		sampler.mMipFilter = FO_NONE;
		sampler.mU = sampler.mV = sampler.mW = TAM_CLAMP;
		this->impl->sampler = this->mHlmsManager->getSamplerblock(sampler);
		sampler.mMinFilter = FO_ANISOTROPIC; sampler.mMagFilter = FO_ANISOTROPIC; sampler.mMipFilter = FO_ANISOTROPIC;
		sampler.mMaxAnisotropy = 4;
		this->impl->smooth = this->mHlmsManager->getSamplerblock(sampler);
	}
	this->impl->indexed_materials[material] = {index,palette};
}
void World3DOgreInstancedHlms::SetSky(const HlmsDatablock *material, Sky sky)
{
	if (sky.cloud || sky.shadow || sky.shine) this->impl->skies[material] = sky; else this->impl->skies.erase(material);
}
void World3DOgreInstancedHlms::SetSurroundings(const Surroundings &light) { this->impl->listener.light = light; }
void World3DOgreInstancedHlms::UnbindIndexedMaterial(const HlmsDatablock *material)
{
	this->impl->indexed_materials.erase(material);
	if (this->impl->indexed_materials.empty() && this->impl->sampler) {
		this->mHlmsManager->destroySamplerblock(this->impl->sampler);
		this->mHlmsManager->destroySamplerblock(this->impl->smooth);
		this->impl->sampler = this->impl->smooth = nullptr;
	}
}

/**
 * Colour of a texel from the palette, or from a 32-bit picture. The alpha of a picture says what the texel is:
 * 1 its own colour, 1/2 a shade of the company colour, 0 an animated colour of the palette.
 */
static String PictureColour(bool picture)
{
#if defined(_WIN32)
	String code = "\n#define W3D_PALETTE(at) w3dPaletteTexture.SampleLevel(w3dPaletteSampler,float2((at+0.5f)/256.0f,0.5f),0)\n#define W3D_MIX lerp\n#define W3D_INDEX w3dIndexTexture.SampleLevel(w3dIndexSampler,inPs.w3dUv,0)\n#define W3D_PICTURE w3dIndexTexture.Sample(w3dIndexSampler,inPs.w3dUv)\n#define W3D_DDX ddx\n#define W3D_DDY ddy\n#define W3D_DISCARD discard\n#define W3D_SHADOW(at) w3dShadowTexture.SampleLevel(w3dShadowSampler,at,0).x\n#define W3D_MIRROR(at) w3dMirrorTexture.SampleLevel(w3dMirrorSampler,at,0)\n";
#else
	String code = "\n#define W3D_PALETTE(at) w3dPaletteTexture.sample(w3dPaletteSampler,float2((at+0.5f)/256.0f,0.5f),level(0))\n#define W3D_MIX mix\n#define W3D_INDEX w3dIndexTexture.sample(w3dIndexSampler,inPs.w3dUv,level(0))\n#define W3D_PICTURE w3dIndexTexture.sample(w3dIndexSampler,inPs.w3dUv)\n#define W3D_DDX dfdx\n#define W3D_DDY dfdy\n#define W3D_DISCARD discard_fragment()\n#define W3D_SHADOW(at) w3dShadowTexture.sample(w3dShadowSampler,at,level(0)).x\n#define W3D_MIRROR(at) w3dMirrorTexture.sample(w3dMirrorSampler,at,level(0))\n";
#endif
	if (!picture) return code + R"(
uint w3dIndex = uint(floor(clamp(W3D_INDEX.r,0.0f,1.0f)*255.0f+0.5f));
float4 w3dPaletteColour = W3D_PALETTE(float(w3dIndex));
)";
	return code + R"(
uint w3dIndex = 1u;
float4 w3dTexel = W3D_PICTURE;
float w3dShade = clamp(w3dTexel.r,0.0f,0.999f);
float w3dStep = 198.0f + floor(w3dShade*7.0f);
float4 w3dSpecial = W3D_MIX(W3D_PALETTE(w3dStep),W3D_PALETTE(w3dStep+1.0f),w3dShade*7.0f-floor(w3dShade*7.0f));
if(w3dTexel.a < 0.25f) {
	float w3dWave = floor(w3dShade*4.0f);
	float w3dPart = w3dShade*4.0f-w3dWave;
	float4 w3dWater = W3D_MIX(W3D_PALETTE(245.0f+w3dWave),W3D_PALETTE(246.0f+w3dWave),w3dPart);
	float4 w3dGlint = W3D_MIX(W3D_PALETTE(250.0f+w3dWave),W3D_PALETTE(251.0f+w3dWave),w3dPart);
	w3dSpecial = w3dTexel.a > 0.002f ? W3D_PALETTE(226.0f+floor(w3dTexel.a*255.0f+0.5f)) : W3D_MIX(w3dWater,w3dGlint,w3dTexel.b);
}
float4 w3dPaletteColour = float4(W3D_MIX(w3dTexel.rgb,w3dSpecial.rgb,clamp(2.0f-2.0f*w3dTexel.a,0.0f,1.0f)),1.0f);
)";
}
/** The clouds of cloud_presenter.cpp once more: how much of one lies over a point on the level of the clouds. */
static String SkyFunctions()
{
	return R"(
float w3dCloudCover( float2 at, float2 drift )
{
	float2 q = ( at - drift ) / 36.0f;
	float2 cell = floor( q );
	uint h = uint( int( cell.x ) & 31 ) * 374761393u + uint( int( cell.y ) & 31 ) * 668265263u + 1013904223u;
	h = ( h ^ ( h >> 13u ) ) * 1274126177u;
	h ^= h >> 16u;
	if( ( h & 255u ) >= 140u ) return 0.0f;
	float2 d = ( q - cell - 0.5f - ( float2( float( ( h >> 8u ) & 15u ), float( ( h >> 12u ) & 15u ) ) / 15.0f - 0.5f ) * 0.36f ) * 36.0f;
	float size = 0.55f + 0.85f * float( ( h >> 16u ) & 15u ) / 15.0f;
	float turn = float( ( h >> 20u ) & 15u ) / 15.0f * 6.2831853f;
	d = float2( d.x * cos( turn ) - d.y * sin( turn ), d.x * sin( turn ) + d.y * cos( turn ) ) / size;
	d = abs( d + float2( 0.0f, ( d.x > 0.0f ? 1.0f : -1.0f ) * ( float( h >> 28u ) / 15.0f - 0.5f ) * 1.6f ) ) / float2( 7.4f, 4.4f );
	return 1.0f - smoothstep( 0.88f, 0.98f, max( max( d.x, d.y ), ( d.x + d.y ) * 0.72f ) ); // Corners like those of the clouds.
}
)";
}
/**
 * What the passes before the picture need, and the shadows they leave on it.
 * The sun and the direction are those of sun_light.h. Every normal of a model points up, so the side of a wall comes
 * from its place on the screen. Walls away from the sun are dark in the pictures already.
 */
static String SunColour()
{
	return R"(
float w3dLit = 1.0f;
#if @value(w3d_pass_mirror)
if(inPs.w3dWorld.y < passBuf.w3dDrift.z + 0.012f) W3D_DISCARD;
#endif
#if @value(w3d_shadow_taps)
{
	float3 w3dSide = cross(W3D_DDX(inPs.w3dWorld),W3D_DDY(inPs.w3dWorld));
	w3dSide *= (dot(w3dSide,passBuf.w3dEye.xyz - inPs.w3dWorld) < 0.0f ? -1.0f : 1.0f)/max(length(w3dSide),1e-12f);
	float w3dFacing = dot(w3dSide,float3(-0.5418f,0.8209f,0.1806f));
	float4 w3dSpot = float4(inPs.w3dWorld + w3dSide*(1.5f*passBuf.w3dDrift.w + 0.004f),1.0f);
	float3 w3dMap = float3(dot(passBuf.w3dSun0,w3dSpot),dot(passBuf.w3dSun1,w3dSpot),dot(passBuf.w3dSun2,w3dSpot));
	float2 w3dEdge = abs(w3dMap.xy*2.0f - 1.0f);
	float w3dHold = clamp(w3dFacing*5.0f,0.0f,1.0f)*(1.0f - smoothstep(0.85f,0.98f,max(w3dEdge.x,w3dEdge.y)));
	if(w3dHold > 0.0f) {
		const int w3dTaps = @value(w3d_shadow_taps);
		float2 w3dCell = w3dMap.xy*passBuf.w3dSize.x - 0.5f*float(w3dTaps - 1);
		float2 w3dPart = w3dCell - floor(w3dCell);
		w3dCell = (floor(w3dCell) + 0.5f)*passBuf.w3dSize.y;
		float w3dDark = 0.0f;
		for(int w3dRow = 0; w3dRow < w3dTaps; ++w3dRow) for(int w3dColumn = 0; w3dColumn < w3dTaps; ++w3dColumn) {
			float w3dShare = (w3dColumn == 0 ? 1.0f - w3dPart.x : w3dColumn == w3dTaps - 1 ? w3dPart.x : 1.0f)*(w3dRow == 0 ? 1.0f - w3dPart.y : w3dRow == w3dTaps - 1 ? w3dPart.y : 1.0f);
			w3dDark += W3D_SHADOW(w3dCell + float2(float(w3dColumn),float(w3dRow))*passBuf.w3dSize.y) < w3dMap.z ? w3dShare : 0.0f;
		}
		w3dLit = 1.0f - w3dHold*w3dDark/float((w3dTaps - 1)*(w3dTaps - 1));
	}
	w3dPaletteColour.rgb *= W3D_MIX(float3(0.42f,0.47f,0.58f),float3(1.0f,1.0f,1.0f),w3dLit);
}
#endif
)";
}
/** Shadows of the clouds on everything, and the sky, the sun and the things on the shore in the water. */
static String SkyColour(bool shadow, bool shine, bool picture)
{
	String code;
	if (shadow) code += "w3dPaletteColour.rgb *= 1.0f - 0.34f * w3dCloudCover(inPs.w3dWorld.xz + (11.0f - inPs.w3dWorld.y) * float2(-0.66f,0.22f), passBuf.w3dDrift.xy);\n";
	if (shine) {
		code += picture ? "float w3dWet = 1.0f - smoothstep(0.0f,0.25f,w3dTexel.a); if(w3dTexel.a > 0.002f && w3dTexel.a < 0.12f) w3dWet = 0.0f;\n" : "float w3dWet = w3dIndex >= 245u && w3dIndex < 255u ? 1.0f : 0.0f;\n";
		code += R"(
if(w3dWet > 0.0f) {
	float3 w3dRay = passBuf.w3dEye.xyz - inPs.w3dWorld;
	float w3dFar = length(w3dRay);
	w3dRay /= w3dFar;
	float2 w3dAt = inPs.w3dWorld.xz;
	float w3dTime = passBuf.w3dEye.w;
	float w3dWarp = sin(dot(w3dAt,float2(0.31f,0.83f)) + w3dTime*0.4f) + sin(dot(w3dAt,float2(-0.77f,0.42f)) - w3dTime*0.3f);
	float2 w3dTilt = float2(1.0f,0.35f)*cos(dot(w3dAt,float2(1.0f,0.35f))*7.1f + w3dTime*1.3f + w3dWarp)
		+ float2(-0.6f,1.0f)*cos(dot(w3dAt,float2(-0.6f,1.0f))*10.3f + w3dTime*1.7f - w3dWarp*1.7f)
		+ clamp(1.7f - w3dFar*0.03f,0.0f,1.0f)*(float2(0.5f,-1.0f)*cos(dot(w3dAt,float2(0.5f,-1.0f))*17.7f + w3dTime*2.3f + w3dWarp*2.3f)
		+ float2(1.0f,0.9f)*cos(dot(w3dAt,float2(1.0f,0.9f))*27.0f - w3dTime*2.9f - w3dWarp*3.1f)); // Far away the short waves would only flicker.
	float3 w3dUp = normalize(float3(w3dTilt.x*0.05f,1.0f + w3dFar*0.006f,w3dTilt.y*0.05f));
	float3 w3dBack = reflect(-w3dRay,w3dUp);
	w3dBack.y = max(w3dBack.y,0.03f);
	float3 w3dSky = W3D_MIX(float3(0.55f,0.68f,0.80f),float3(0.13f,0.33f,0.68f),sqrt(clamp(w3dBack.y,0.0f,1.0f)));
	CLOUDS
	float w3dFresnel = 0.10f + 0.90f*pow(1.0f - clamp(dot(w3dRay,w3dUp),0.0f,1.0f),4.0f);
#if @value(w3d_mirror)
	if(abs(inPs.w3dWorld.y - passBuf.w3dDrift.z) < 0.03f) {
		float4 w3dSpot = float4(inPs.w3dWorld,1.0f);
		float3 w3dPlace = float3(dot(passBuf.w3dScreen0,w3dSpot),dot(passBuf.w3dScreen1,w3dSpot),dot(passBuf.w3dScreen3,w3dSpot));
		float4 w3dSeen = W3D_MIRROR(w3dPlace.xy/w3dPlace.z*float2(0.5f,-0.5f) + 0.5f + w3dTilt*0.012f/(4.0f + w3dFar));
		w3dSky = w3dSky*(1.0f - w3dSeen.a) + w3dSeen.rgb;
		w3dFresnel = max(w3dFresnel,0.45f*w3dSeen.a);
	}
#endif
	float w3dSun = pow(clamp(dot(w3dBack,normalize(float3(-0.74f,0.62f,0.25f))),0.0f,1.0f),260.0f);
	w3dPaletteColour.rgb = W3D_MIX(w3dPaletteColour.rgb,w3dSky,w3dFresnel*w3dWet) + float3(1.0f,0.93f,0.78f)*w3dSun*0.38f*w3dWet*w3dLit;
}
)";
		code.replace(code.find("CLOUDS"),6,shadow ? "w3dSky = W3D_MIX(w3dSky,float3(0.90f,0.92f,0.95f),0.55f*w3dCloudCover(w3dAt + w3dBack.xz/w3dBack.y*(11.0f - inPs.w3dWorld.y),passBuf.w3dDrift.xy));" : "");
	}
	return code;
}
void World3DOgreInstancedHlms::Pieces(Renderable *renderable, PiecesMap *pieces)
{
	for (const auto stage : {VertexShader, PixelShader}) pieces[stage]["custom_passBuffer"] = "\nfloat4 w3dEye;\nfloat4 w3dDrift;\nfloat4 w3dSun0;\nfloat4 w3dSun1;\nfloat4 w3dSun2;\nfloat4 w3dScreen0;\nfloat4 w3dScreen1;\nfloat4 w3dScreen2;\nfloat4 w3dScreen3;\nfloat4 w3dSize;\n";
	const bool instanced=this->impl->bindings.contains(renderable);
	const bool indexed=this->impl->indexed_materials.contains(renderable->getDatablock());
	if (!instanced && !indexed && !this->getProperty(HlmsBaseProp::Colour)) return;
	if (indexed) this->setProperty("world3d_indexed",1);
	const bool picture=indexed && this->impl->indexed_materials.at(renderable->getDatablock()).index->getPixelFormat()==PFG_BC3_UNORM_SRGB;
	if (picture) this->setProperty("world3d_picture",1);
	this->setProperty("world3d_vertex_colour",1);
	const auto skies=this->impl->skies.find(renderable->getDatablock());
	const Sky sky=skies==this->impl->skies.end() || this->getProperty(HlmsBaseProp::ShadowCaster)?Sky{}:skies->second;
	const bool any_sky=indexed || sky.cloud || sky.shadow || sky.shine; ///< Needs the place in the world.
	if (sky.cloud) this->setProperty("world3d_sky_cloud",1);
	if (sky.shadow) this->setProperty("world3d_cloud_shadow",1);
	if (sky.shine) this->setProperty("world3d_water_shine",1);
	if (any_sky) {
		pieces[VertexShader]["custom_vs_posExecution"] = "outVs.w3dWorld = worldPos.xyz;\n";
		pieces[PixelShader]["custom_ps_functions"] = SkyFunctions();
		/* The sun keeps the depth of what it sees; the mirror remembers where it saw something. */
		pieces[PixelShader]["custom_ps_posExecution"] = "\n#if @value(w3d_pass_sun)\noutPs.colour0 = float4(dot(passBuf.w3dSun2,float4(inPs.w3dWorld,1.0f)),0.0f,0.0f,1.0f);\n#endif\n#if @value(w3d_pass_mirror)\noutPs.colour0.w = 1.0f;\n#endif\n";
	}
	/* Plain ground lies hidden under the pictures; seen from below it would cover the whole mirror. */
	if (!indexed) pieces[PixelShader]["custom_ps_preExecution"] = "\n#if @value(w3d_pass_mirror)\n"
#if defined(_WIN32)
		"discard;"
#else
		"discard_fragment();"
#endif
		"\n#endif\n";
	if (instanced) this->setProperty("world3d_instances",1);
#if defined(_WIN32)
	/* The same pieces as the Metal ones below, in the dialect of OGRE's HLSL templates. */
	pieces[VertexShader]["custom_vs_attributes"] = "float4 w3dVertexColour : COLOR0;\n";
	pieces[VertexShader]["custom_vs_uniformDeclaration"] = instanced ? "ReadOnlyBuffer( 31, float4, w3dStream );\n" : "";
	const String varyings = String("INTERPOLANT( float4 w3dTint, @counter(texcoord) );\n") +
		(any_sky ? "INTERPOLANT( float3 w3dWorld, @counter(texcoord) );\n" : "") + (instanced ? "FLAT_INTERPOLANT( uint4 w3dObjectId, @counter(texcoord) );\n" : "") + (indexed ? "INTERPOLANT( float2 w3dUv, @counter(texcoord) );\n" : "");
	pieces[VertexShader]["custom_VStoPS"] = varyings;
	pieces[PixelShader]["custom_VStoPS"] = varyings;
	pieces[VertexShader]["custom_vs_preExecution"] = instanced ? R"(
uint w3dOffset = input.drawId * 7u;
float4 w3dRow0 = readOnlyFetch( w3dStream, w3dOffset );
float4 w3dRow1 = readOnlyFetch( w3dStream, w3dOffset+1u );
float4 w3dRow2 = readOnlyFetch( w3dStream, w3dOffset+2u );
float4 w3dLocal = input.vertex;
input.vertex = float4(dot(w3dRow0,w3dLocal),dot(w3dRow1,w3dLocal),dot(w3dRow2,w3dLocal),1.0f);
#if @value(hlms_normal)
float3 w3dNormal = float3(dot(cross(w3dRow1.xyz,w3dRow2.xyz),input.normal),dot(cross(w3dRow2.xyz,w3dRow0.xyz),input.normal),dot(cross(w3dRow0.xyz,w3dRow1.xyz),input.normal));
float w3dDet = dot(w3dRow0.xyz,cross(w3dRow1.xyz,w3dRow2.xyz));
if(w3dDet < 0) w3dNormal = -w3dNormal;
input.normal = dot(w3dNormal,w3dNormal)>0 ? normalize(w3dNormal) : float3(0,1,0);
#endif
float w3dWeight = W3D_COMPANY_WEIGHT;
outVs.w3dTint = input.w3dVertexColour * readOnlyFetch( w3dStream, w3dOffset+3u ) * lerp(float4(1,1,1,1),readOnlyFetch( w3dStream, w3dOffset+4u ),w3dWeight);
outVs.w3dObjectId = asuint(readOnlyFetch( w3dStream, w3dOffset+5u ));
input.drawId = asuint(readOnlyFetch( w3dStream, w3dOffset+6u )).x;
)" : "outVs.w3dTint = input.w3dVertexColour;\n";
	if (instanced) {
		auto &vertex = pieces[VertexShader]["custom_vs_preExecution"];
		const String weight = this->getProperty("hlms_uv_count") > 1 ? "input.uv1.x" : "0.0f";
		vertex.replace(vertex.find("W3D_COMPANY_WEIGHT"),18,weight);
	}
	const String material_index = this->getProperty("lower_gpu_overhead") ? "0u" : "worldMaterialIdx[inPs.drawId].x & 0x1FFu";
	if (indexed) {
		pieces[VertexShader]["custom_vs_preExecution"] += "outVs.w3dUv = input.uv0.xy;\noutVs.w3dTint = input.w3dVertexColour;\n";
		pieces[PixelShader]["custom_ps_uniformDeclaration"] = R"(
Texture2D<float4> w3dIndexTexture : register(t@value(w3dIndexTexture));
Texture2D<float4> w3dPaletteTexture : register(t@value(w3dPaletteTexture));
SamplerState w3dIndexSampler : register(s@value(w3dIndexTexture));
SamplerState w3dPaletteSampler : register(s@value(w3dPaletteTexture));
Texture2D<float4> w3dShadowTexture : register(t@value(w3dShadowTexture));
Texture2D<float4> w3dMirrorTexture : register(t@value(w3dMirrorTexture));
SamplerState w3dShadowSampler : register(s@value(w3dShadowTexture));
SamplerState w3dMirrorSampler : register(s@value(w3dMirrorTexture));
)";
		pieces[PixelShader]["custom_ps_preExecution"] = PictureColour(picture) + SunColour() + SkyColour(sky.shadow,sky.shine,picture) + R"(
uint w3dMaterialIndex = )" + material_index + R"(;
float w3dOpacity = w3dPaletteColour.a * materialArray[w3dMaterialIndex].bgDiffuse.w;
if(w3dIndex == 0u || w3dOpacity <= 0.0f || materialArray[w3dMaterialIndex].kD.w > w3dOpacity) discard;
)";
	}
	pieces[PixelShader]["custom_ps_posMaterialLoad"] = "#undef material\nMaterial material = materialArray[" + material_index + R"(];
material.bgDiffuse *= inPs.w3dTint;
material.emissive.xyz *= inPs.w3dTint.xyz;
material.F0.w *= inPs.w3dTint.w;
)";
#else
	pieces[VertexShader]["custom_vs_attributes"] = "float4 w3dVertexColour [[attribute(VES_DIFFUSE)]];\n";
	pieces[VertexShader]["custom_vs_uniformDeclaration"] = instanced ? ", uint w3dInstanceId [[instance_id]], device const float4 *w3dStream [[buffer(TEX_SLOT_START+1)]]\n" : "";
	const String varyings = String(instanced ? "float4 w3dTint; uint4 w3dObjectId [[flat]];\n" : "float4 w3dTint;\n") + (indexed ? "float2 w3dUv;\n" : "") + (any_sky ? "float3 w3dWorld;\n" : "");
	pieces[VertexShader]["custom_VStoPS"] = varyings;
	pieces[PixelShader]["custom_VStoPS"] = varyings;
	pieces[VertexShader]["custom_vs_preExecution"] = instanced ? R"(
uint w3dOffset = w3dInstanceId * 7u;
float4 w3dRow0 = w3dStream[w3dOffset];
float4 w3dRow1 = w3dStream[w3dOffset+1u];
float4 w3dRow2 = w3dStream[w3dOffset+2u];
float4 w3dLocal = input.position;
input.position = float4(dot(w3dRow0,w3dLocal),dot(w3dRow1,w3dLocal),dot(w3dRow2,w3dLocal),1.0f);
#if @value(hlms_normal)
float3 w3dNormal = float3(dot(cross(w3dRow1.xyz,w3dRow2.xyz),input.normal),dot(cross(w3dRow2.xyz,w3dRow0.xyz),input.normal),dot(cross(w3dRow0.xyz,w3dRow1.xyz),input.normal));
float w3dDet = dot(w3dRow0.xyz,cross(w3dRow1.xyz,w3dRow2.xyz));
if(w3dDet < 0) w3dNormal = -w3dNormal;
input.normal = dot(w3dNormal,w3dNormal)>0 ? normalize(w3dNormal) : float3(0,1,0);
#endif
float w3dWeight = W3D_COMPANY_WEIGHT;
outVs.w3dTint = input.w3dVertexColour * w3dStream[w3dOffset+3u] * mix(float4(1.0f),w3dStream[w3dOffset+4u],w3dWeight);
outVs.w3dObjectId = as_type<uint4>(w3dStream[w3dOffset+5u]);
input.drawId = ushort(as_type<uint4>(w3dStream[w3dOffset+6u]).x);
)" : "outVs.w3dTint = input.w3dVertexColour;\n";
	if (instanced) {
		auto &vertex = pieces[VertexShader]["custom_vs_preExecution"];
		const String weight = this->getProperty("hlms_uv_count") > 1 ? "input.uv1.x" : "0.0f";
		vertex.replace(vertex.find("W3D_COMPANY_WEIGHT"),18,weight);
	}
	if (indexed) {
		pieces[VertexShader]["custom_vs_preExecution"] += "outVs.w3dUv = input.uv0.xy;\noutVs.w3dTint = input.w3dVertexColour;\n";
		pieces[PixelShader]["custom_ps_uniformDeclaration"] = R"(
, texture2d<float> w3dIndexTexture [[texture(@value(w3dIndexTexture))]]
, texture2d<float> w3dPaletteTexture [[texture(@value(w3dPaletteTexture))]]
, sampler w3dIndexSampler [[sampler(@value(w3dIndexTexture))]]
, sampler w3dPaletteSampler [[sampler(@value(w3dPaletteTexture))]]
, texture2d<float> w3dShadowTexture [[texture(@value(w3dShadowTexture))]]
, texture2d<float> w3dMirrorTexture [[texture(@value(w3dMirrorTexture))]]
, sampler w3dShadowSampler [[sampler(@value(w3dShadowTexture))]]
, sampler w3dMirrorSampler [[sampler(@value(w3dMirrorTexture))]]
)";
		pieces[PixelShader]["custom_ps_preExecution"] = PictureColour(picture) + SunColour() + SkyColour(sky.shadow,sky.shine,picture) + R"(
#if @value(lower_gpu_overhead)
uint w3dMaterialIndex = 0u;
#else
uint w3dMaterialIndex = uint(inPs.materialId);
#endif
float w3dOpacity = w3dPaletteColour.a * materialArray[w3dMaterialIndex].bgDiffuse.w;
if(w3dIndex == 0u || w3dOpacity <= 0.0f || materialArray[w3dMaterialIndex].kD.w > w3dOpacity) discard_fragment();
)";
	}
	pieces[PixelShader]["custom_ps_posMaterialLoad"] = String("#undef material\n") + (this->getProperty("lower_gpu_overhead") ? "Material material = materialArray[0];\n" : "Material material = materialArray[inPs.materialId];\n") + R"(
material.bgDiffuse *= inPs.w3dTint;
material.emissive.xyz *= inPs.w3dTint.xyz;
material.F0.w *= inPs.w3dTint.w;
)";
#endif
	if (sky.cloud) pieces[PixelShader]["custom_ps_posMaterialLoad"] += "float w3dVeil = smoothstep(14.0f,29.0f,distance(passBuf.w3dEye.xyz,inPs.w3dWorld));\nif(w3dVeil < 0.02f) "
#if defined(_WIN32)
		"discard"
#else
		"discard_fragment()"
#endif
		";\nmaterial.F0.w *= w3dVeil;\n";
	if (indexed) pieces[PixelShader]["custom_ps_posMaterialLoad"] = "#undef material\nMaterial material = materialArray[w3dMaterialIndex];\nmaterial.bgDiffuse *= w3dPaletteColour;\nmaterial.bgDiffuse.xyz *= inPs.w3dTint.xyz;\nmaterial.F0.w *= inPs.w3dTint.w;\nmaterial.emissive.xyz *= w3dPaletteColour.xyz * inPs.w3dTint.xyz;\n";
}
void World3DOgreInstancedHlms::calculateHashForPreCreate(Renderable *r, PiecesMap *pieces)
{
	HlmsPbs::calculateHashForPreCreate(r,pieces); this->Pieces(r,pieces);
}
void World3DOgreInstancedHlms::calculateHashForPreCaster(Renderable *r, PiecesMap *pieces, const PiecesMap *normal)
{
	HlmsPbs::calculateHashForPreCaster(r,pieces,normal); this->Pieces(r,pieces);
}
void World3DOgreInstancedHlms::BindIndexedTextures(Renderable *renderable, CommandBuffer *commands)
{
	const auto found = this->impl->indexed_materials.find(renderable->getDatablock());
	if (found == this->impl->indexed_materials.end()) return;
	*commands->addCommand<CbTexture>() = CbTexture(static_cast<uint16>(this->mTexUnitSlotStart-4),found->second.index,found->second.index->getPixelFormat()==PFG_BC3_UNORM_SRGB?this->impl->smooth:this->impl->sampler);
	*commands->addCommand<CbTexture>() = CbTexture(static_cast<uint16>(this->mTexUnitSlotStart-3),found->second.palette,this->impl->sampler);
	const auto &listener = this->impl->listener;
	*commands->addCommand<CbTexture>() = CbTexture(static_cast<uint16>(this->mTexUnitSlotStart-2),listener.Shadows()?listener.light.shadow:found->second.palette,this->impl->sampler);
	*commands->addCommand<CbTexture>() = CbTexture(static_cast<uint16>(this->mTexUnitSlotStart-1),listener.Mirror()?listener.light.image:found->second.palette,this->impl->smooth);
}
uint32 World3DOgreInstancedHlms::fillBuffersForV2(const HlmsCache *cache, const QueuedRenderable &queued, bool caster, uint32 last_hash, CommandBuffer *commands)
{
	const auto found = this->impl->bindings.find(queued.renderable);
	if (found == this->impl->bindings.end()) {
		this->impl->active = nullptr;
		const uint32 index = HlmsPbs::fillBuffersForV2(cache,queued,caster,last_hash,commands);
		this->BindIndexedTextures(queued.renderable,commands);
		return index;
	}
	const Batch *batch = found->second.batch;
	/* Queue depth sorting may interleave independently owned batches. Keep one
	 * submission window for equal material/shader state,not one per owner. */
	if (!this->impl->active || this->impl->material!=queued.renderable->getDatablock() || last_hash!=cache->hash || this->impl->active->written==this->impl->active->capacity) {
		const uint32 base = HlmsPbs::fillBuffersForV2(cache,queued,caster,last_hash,commands);
		/* Rounded up, so that a growing world does not replace the buffers for every new instance. */
		const size_t capacity = std::min(Impl::MAX_STREAM_INSTANCES,std::bit_ceil(std::max(size_t{256},this->impl->instances)));
		if (this->impl->next_stream == this->impl->streams.size()) this->impl->streams.emplace_back();
		auto &stream = this->impl->streams[this->impl->next_stream++];
		if(stream.capacity<capacity) {
			if(stream.buffer) {
				this->mVaoManager->waitForTailFrameToFinish();
				if (stream.buffer->getMappingState() != MS_UNMAPPED) stream.buffer->unmap(UO_UNMAP_ALL);
				this->mVaoManager->destroyReadOnlyBuffer(stream.buffer);
			}
			stream.buffer=this->mVaoManager->createReadOnlyBuffer(PFG_RGBA32_FLOAT,(capacity+4096)*sizeof(Impl::GpuRecord),BT_DYNAMIC_PERSISTENT,nullptr,false);stream.capacity=capacity;
		}
		stream.mapped = static_cast<Impl::GpuRecord *>(stream.buffer->map(0,(stream.capacity+4096)*sizeof(Impl::GpuRecord))); stream.written = 0; stream.base = base;
		*commands->addCommand<CbShaderBuffer>() = CbShaderBuffer(VertexShader,STREAM_SLOT,stream.buffer,0,0);
		this->impl->active = &stream;
		this->impl->material=queued.renderable->getDatablock();
	}
	auto &stream = *this->impl->active;
	const uint32 index = stream.base + static_cast<uint32>(stream.written++);
	stream.mapped[index] = {batch->data[found->second.index],{stream.base,0,0,0}};
	this->BindIndexedTextures(queued.renderable,commands);
	return index;
}
void World3DOgreInstancedHlms::preCommandBufferExecution(CommandBuffer *commands)
{
	for (auto &stream : this->impl->streams) if (stream.mapped) { stream.buffer->unmap(UO_KEEP_PERSISTENT); stream.mapped = nullptr; }
	this->impl->active = nullptr;
	HlmsPbs::preCommandBufferExecution(commands);
}
void World3DOgreInstancedHlms::frameEnded()
{
	this->impl->next_stream = 0;
	this->impl->active = nullptr;
	HlmsPbs::frameEnded();
}
