/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file effect_volume.cpp Rough stones of flat faces like the land and the trees. They cannot be seen through; they dissolve by shrinking. */
#include "effect_volume.h"
#include "sun_light.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
namespace World3D::Frontend {
namespace {
using Snapshot::EffectClass;
struct Colour {float r,g,b;};
Colour Mix(Colour a,Colour b,float t) {t=std::clamp(t,0.f,1.f);return {a.r+(b.r-a.r)*t,a.g+(b.g-a.g)*t,a.b+(b.b-a.b)*t};}
/** Linear light. */
constexpr Colour STEAM{.80f,.82f,.85f},ASH{.20f,.19f,.19f},SOOT{.030f,.028f,.027f},DUST{.30f,.24f,.17f},DIESEL{.055f,.052f,.055f};
constexpr Colour WHITE_HOT{1,.82f,.30f},FLAME{1,.24f,.012f},EMBER{.42f,.030f,.003f},ARC{.45f,.75f,1};
struct Puff {
	Vec3 at;float radius,density; ///< A thin puff is a small one.
	Colour edge,core;             ///< Smoke has one colour, the faces of a fire are of all colours between these.
	float glow=0;                 ///< 1 shines by itself, 0 is darker below.
	unsigned seed=0;
};
float Noise(unsigned seed) {seed=(seed^61)^(seed>>16);seed*=9;seed^=seed>>4;seed*=0x27d4eb2d;seed^=seed>>15;return float(seed&0xffff)/65535;}
float Smooth(float a,float b,float x) {x=std::clamp((x-a)/(b-a),0.f,1.f);return x*x*(3-2*x);}
struct Ball {std::vector<Vec3> points;std::vector<uint32_t> indices;};
/** An icosahedron, for the large ones divided once. */
const Ball &Sphere(bool divided) {
	static const std::array<Ball,2> balls=[] {
		const float g=(1+std::sqrt(5.f))/2;Ball whole;whole.points={{-1,g,0},{1,g,0},{-1,-g,0},{1,-g,0},{0,-1,g},{0,1,g},{0,-1,-g},{0,1,-g},{g,0,-1},{g,0,1},{-g,0,-1},{-g,0,1}};
		whole.indices={0,11,5,0,5,1,0,1,7,0,7,10,0,10,11,1,5,9,5,11,4,11,10,2,10,7,6,7,1,8,3,9,4,3,4,2,3,2,6,3,6,8,3,8,9,4,9,5,2,4,11,6,2,10,8,6,7,9,8,1};
		const auto unit=[](Vec3 p){const float l=std::hypot(p.x,p.y,p.z);return Vec3{p.x/l,p.y/l,p.z/l};};for(auto &p:whole.points)p=unit(p);
		Ball out;out.points=whole.points;std::map<std::pair<uint32_t,uint32_t>,uint32_t> middles;
		const auto middle=[&](uint32_t a,uint32_t b){const auto [at,added]=middles.emplace(std::minmax(a,b),uint32_t(out.points.size()));if(added){const auto p=out.points[a],q=out.points[b];out.points.push_back(unit({p.x+q.x,p.y+q.y,p.z+q.z}));}return at->second;};
		for(size_t i=0;i<whole.indices.size();i+=3){const auto a=whole.indices[i],b=whole.indices[i+1],c=whole.indices[i+2],ab=middle(a,b),bc=middle(b,c),ca=middle(c,a);for(const auto index:{a,ab,ca,b,bc,ab,c,ca,bc,ab,bc,ca})out.indices.push_back(index);}
		return std::array{whole,out};
	}();
	return balls[divided];
}
class Cloud {
	std::array<float,2> white;
	void Point(Vec3 p,Vec3 normal,Colour colour,float alpha) {
		auto &m=*this->mesh;if(m.positions.empty())m.bounds={p,p};
		m.bounds.min={std::min(m.bounds.min.x,p.x),std::min(m.bounds.min.y,p.y),std::min(m.bounds.min.z,p.z)};m.bounds.max={std::max(m.bounds.max.x,p.x),std::max(m.bounds.max.y,p.y),std::max(m.bounds.max.z,p.z)};
		m.positions.push_back(p);m.normals.push_back(normal);m.uv0.push_back(this->white);m.colours.push_back({std::clamp(colour.r,0.f,1.f),std::clamp(colour.g,0.f,1.f),std::clamp(colour.b,0.f,1.f),std::clamp(alpha,0.f,1.f)});m.company_mask.push_back(0);
	}
public:
	std::shared_ptr<Scene::MeshDescriptor> mesh=std::make_shared<Scene::MeshDescriptor>();
	explicit Cloud(std::array<float,2> white):white(white) {}
	void Add(const Puff &puff) {
		const float size=puff.radius*std::pow(std::min(1.f,puff.density/.45f),.6f);if(puff.density<.01f || size<.003f)return;
		const auto &ball=Sphere(puff.radius>.3f);const float turn=6*Noise(puff.seed*3+5),c=std::cos(turn),s=std::sin(turn);
		std::vector<Vec3> points;
		for(size_t k=0;k<ball.points.size();++k){const auto &p=ball.points[k];const float r=size*(.86f+.36f*Noise(puff.seed*50+unsigned(k)));points.push_back({puff.at.x+(p.x*c+p.z*s)*r,puff.at.y+p.y*r,puff.at.z+(p.z*c-p.x*s)*r});}
		this->Stone(points,ball.indices,[&](float sun,size_t face) {
			const Colour own=Mix(puff.edge,puff.core,Noise(puff.seed*17+unsigned(face)));const float light=puff.glow+(1-puff.glow)*(.72f+.38f*sun);
			return Colour{own.r*light,own.g*light,own.b*light};
		});
	}
	/** Flat faces like those of the land and the trees, each with one shade that depends on how it is turned to the sun. */
	template <typename Shade> void Stone(const std::vector<Vec3> &points,const std::vector<uint32_t> &indices,Shade shade) {
		for(size_t i=0;i<indices.size();i+=3) {
			const Vec3 a=points[indices[i]],b=points[indices[i+1]],c=points[indices[i+2]],u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};
			Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const float l=std::hypot(n.x,n.y,n.z);if(l<1e-5f)continue;n={n.x/l,n.y/l,n.z/l};
			const Colour colour=shade(n.x*TO_SUN.x+n.y*TO_SUN.y+n.z*TO_SUN.z,i/3);
			const auto first=uint32_t(this->mesh->positions.size());for(const auto &p:{a,b,c})this->Point(p,n,colour,1);
			for(uint32_t k=0;k<3;++k)this->mesh->indices.push_back(first+k);
		}
	}
	/** A thin bright streak from the middle outwards. */
	void Streak(Vec3 from,Vec3 to,float width,Colour colour,float alpha) {
		if(alpha<.01f)return;const Vec3 d{to.x-from.x,to.y-from.y,to.z-from.z};const float l=std::hypot(d.x,d.y,d.z);if(l<1e-4f)return;
		Vec3 side=std::abs(d.y)<.9f*l?Vec3{-d.z,0,d.x}:Vec3{1,0,0};const float s=std::hypot(side.x,side.y,side.z);side={side.x/s*width,side.y/s*width,side.z/s*width};const Vec3 up{(d.y*side.z-d.z*side.y)/l,(d.z*side.x-d.x*side.z)/l,(d.x*side.y-d.y*side.x)/l};
		const auto first=uint32_t(this->mesh->positions.size());const Vec3 n{0,1,0};
		this->Point(from,n,colour,alpha);
		for(unsigned i=0;i<3;++i){const float a=2*std::numbers::pi_v<float>*i/3,c=std::cos(a),q=std::sin(a);this->Point({from.x+d.x*.35f+side.x*c+up.x*q,from.y+d.y*.35f+side.y*c+up.y*q,from.z+d.z*.35f+side.z*c+up.z*q},n,colour,alpha);}
		this->Point(to,n,colour,alpha);
		for(uint32_t i=0;i<3;++i){const uint32_t a=first+1+i,b=first+1+(i+1)%3;for(const auto index:{first,a,b,first+4,b,a})this->mesh->indices.push_back(index);}
	}
};
/** Clouds that appear, spread and dissolve once. */
void Billow(Cloud &out,float t,float small,float large,float density,Colour young,Colour old,unsigned seed) {
	const float radius=small+(large-small)*std::sqrt(t),spread=radius*1.05f,left=density*(1-Smooth(.25f,1,t))*Smooth(-.06f,.05f,t);
	const Colour colour=Mix(young,old,t*1.4f);
	for(unsigned i=0;i<6;++i) {
		const float a=2*std::numbers::pi_v<float>*(i/6.f+.12f*Noise(seed+i)),far=spread*(i?.45f+.5f*Noise(seed+i+20):0);
		out.Add({{far*std::cos(a),spread*(Noise(seed+i+40)-.45f)*.9f,far*std::sin(a)},radius*(.62f+.35f*Noise(seed+i+60)),left*(.7f+.3f*Noise(seed+i+80)),colour,colour,0,seed+i});
	}
}
/** A column fed from below without end; phase 0 and 1 are the same moment. The wind bends it more the higher it gets. */
void Column(Cloud &out,float phase,unsigned puffs,float height,float drift,float small,float large,float density,Colour low,Colour high,unsigned seed) {
	for(unsigned i=0;i<puffs;++i) {
		const float t=(i+phase)/puffs; // After one turn every puff is where the next one was.
		const float left=density*Smooth(0,.10f,t)*(1-Smooth(.35f,1,t)),radius=small+(large-small)*std::pow(t,.75f),sway=radius*.45f;
		// All puffs share their shape, otherwise the column would jump when they change places.
		for(unsigned part=0;part<2;++part) {
			const float a=t*9+part*std::numbers::pi_v<float>;
			out.Add({{drift*t*t+sway*std::cos(a),height*(1-(1-t)*(1-t)*.55f-.45f*(1-t))+radius*.3f*(part?1:-1),drift*.55f*t*t+sway*std::sin(a)},radius,left,Mix(low,high,t*1.5f),Mix(low,high,t*1.5f),0,seed+part});
		}
	}
}
void Explosion(Cloud &out,float t,float size,unsigned puffs,unsigned seed) {
	const float reach=size*(1-std::pow(1-t,3.5f)),heat=1-Smooth(.05f,.62f,t),smoke=Smooth(.08f,.4f,t),left=1-Smooth(.55f,1,t);
	for(unsigned i=0;i<puffs;++i) {
		const float a=i*2.39996f,h=(i+.5f)/puffs,r=std::sqrt(1-h*h),own=.75f+.5f*Noise(seed+i),hot=std::clamp(heat*(.8f+.5f*Noise(seed+i+30)),0.f,1.f);
		const Colour core=hot>.5f?Mix(FLAME,WHITE_HOT,(hot-.5f)*2):hot>.12f?Mix(EMBER,FLAME,(hot-.12f)/.38f):Mix(SOOT,EMBER,hot/.12f),edge=Mix(Mix(SOOT,ASH,t),hot>.45f?FLAME:EMBER,hot*1.3f-smoke*.35f);
		out.Add({{reach*r*std::cos(a)*own*.62f,reach*h*own*.7f+size*.75f*t*t,reach*r*std::sin(a)*own*.62f},size*(.16f+.36f*std::sqrt(t))*(.75f+.5f*Noise(seed+i+60)),(.93f-.18f*smoke)*left,edge,core,std::clamp(hot*1.4f,0.f,1.f),seed+i});
	}
	if(t<.18f)out.Add({{0,size*.25f,0},size*(.35f+2.4f*t),.75f*(1-t/.18f),FLAME,WHITE_HOT,1,seed+90}); // The flash.
	for(unsigned i=0;i<puffs;++i) { // Burning fragments fall back to the ground.
		const float a=i*2.39996f+1,speed=size*(1.5f+1.4f*Noise(seed+i+120)),up=size*(1.6f+1.6f*Noise(seed+i+150)),s=std::max(0.f,t-.05f);const auto at=[&](float w){return Vec3{speed*w*std::cos(a),std::max(-.12f,up*w-size*4.2f*w*w),speed*w*std::sin(a)};};
		out.Streak(at(s),at(t),size*.022f,Mix(FLAME,WHITE_HOT,1-t*2),1-Smooth(.35f,.75f,t));
	}
}
void Sparks(Cloud &out,float t,unsigned seed) {
	const float flash=t<.5f?1-.45f*std::abs(std::sin(t*17)):2*(1-t);
	out.Add({{0,0,0},.055f*(1-.4f*t),.8f*flash,ARC,{1,1,1},1,seed});
	for(unsigned i=0;i<9;++i) {
		const float a=i*2.39996f+t,h=.9f*Noise(seed+i)-.55f,reach=.05f+.17f*t*(.5f+Noise(seed+i+20)),back=reach*.55f;const auto at=[&](float r){return Vec3{r*std::cos(a),r*h-.12f*t*t,r*std::sin(a)};};
		out.Streak(at(back),at(reach),.0045f,{1,.95f,.75f},1-t*t);
	}
}
}
std::shared_ptr<const Scene::MeshDescriptor> BuildSkyCloud(unsigned shape) {
	Cloud cloud({0,0});const unsigned seed=9000+shape*100,heaps=4+unsigned(4.99f*Noise(seed+90));const float length=4.2f+2.4f*Noise(seed+91),width=1.6f+2.6f*Noise(seed+92),top=2*Noise(seed+93)-1;
	const auto &ball=Sphere(true);constexpr Colour LIT{.95f,.95f,.94f},SIDE{.38f,.46f,.60f},BELOW{.26f,.34f,.48f}; ///< White to the sun, blue below.
	for(unsigned i=0;i<heaps;++i) { // Rough stones in a row, the highest somewhere in the middle.
		const float along=(i+.5f)/heaps*2-1,heap=1-.5f*std::abs(along-top*.5f),radius=(1.5f+1.3f*Noise(seed+i))*heap+.5f,turn=6*Noise(seed+i+60),c=std::cos(turn),s=std::sin(turn);
		const Vec3 at{along*length,radius*.45f,(Noise(seed+i+30)-.5f)*2*width*heap};
		std::vector<Vec3> points;
		for(size_t k=0;k<ball.points.size();++k) {
			const auto &p=ball.points[k];const float r=radius*(.80f+.42f*Noise(seed*3+i*50+unsigned(k)));
			const float y=at.y+p.y*r;points.push_back({at.x+(p.x*c+p.z*s)*r*1.15f,y>0?y*.85f:y*.15f,at.z+(p.z*c-p.x*s)*r}); // Clouds have a flat bottom.
		}
		cloud.Stone(points,ball.indices,[&](float sun,size_t){return sun>0?Mix(SIDE,LIT,sun*sun*.25f+sun*.75f):Mix(SIDE,BELOW,-sun*1.3f);});
	}
	return cloud.mesh;
}
std::optional<EffectVolume> BuildEffectVolume(const Snapshot::EffectRecord &e,std::array<float,2> white) {
	constexpr std::array<uint16_t,12> first{3701,3079,3073,3084,2040,3709,3737,3725,1416,4748,2040,2040};
	constexpr float CHIMNEY=.32f; ///< From the middle of a steam engine forward.
	const auto kind=unsigned(e.kind);if(kind>=first.size() || e.kind==EffectClass::Bulldozer || e.kind==EffectClass::Bubble || e.picture<first[kind])return {};
	const unsigned frame=e.picture-first[kind];float ticks=0,life=1;unsigned steps=24;bool looped=false;
	// The game's own clock of each effect, finer than the few pictures it is drawn with.
	switch(e.kind) {
		case EffectClass::ChimneySmoke:looped=true;life=64;steps=64;ticks=frame*8.f+(7-std::min<unsigned>(e.progress,7));break;
		case EffectClass::BreakdownSmoke:looped=true;life=32;steps=32;ticks=frame*8.f+(e.progress&7);break;
		case EffectClass::DieselSmoke:life=48;ticks=frame*8.f+((e.progress-1)&7);break;
		case EffectClass::ElectricSpark:life=18;steps=18;ticks=frame*3.f+std::min<unsigned>(e.progress,2);break;
		case EffectClass::ExplosionLarge:life=64;steps=32;ticks=frame*4.f+(e.progress&3);break;
		case EffectClass::ExplosionSmall:life=48;steps=24;ticks=frame*4.f+(e.progress&3);break;
		default:life=72;steps=36;ticks=frame?frame*16.f-8+((e.progress-4)&15):float((e.progress-12)&15);break; // They start at 12 and change their picture at 4 of 16.
	}
	const unsigned step=std::min(unsigned(ticks/life*steps),steps-1);const float t=(step+(looped?0.f:.5f))/steps;
	EffectVolume out;
	if(e.kind==EffectClass::ChimneySmoke)out.shift={-.115f,-.13f,-.13f}; // Into the mouth of the chimney of the power station.
	if(!looped) {
		const float age=std::min(ticks/life,1.f);out.turn=2*std::numbers::pi_v<float>*Noise(e.key.authoritative_id*31+e.key.generation*17);
		if(e.kind==EffectClass::SteamSmoke || e.kind==EffectClass::DieselSmoke) {
			out.shift={.16f*age*age,.10f+.16f*age,.09f*age*age}; // The roof is higher here than in the flat picture.
			if(e.kind==EffectClass::SteamSmoke && uint8_t(e.direction)<8){const float a=(int(e.direction)+3)%8*std::numbers::pi_v<float>/4;out.shift.x+=CHIMNEY*std::cos(a);out.shift.z-=CHIMNEY*std::sin(a);}
		}
		else if(e.kind==EffectClass::ElectricSpark)out.shift={0,.15f,0}; // At the wire.
		else if(e.kind!=EffectClass::ExplosionLarge && e.kind!=EffectClass::ExplosionSmall)out.shift={.20f*age*age,.18f*age,.11f*age*age};
	}
	static std::map<std::tuple<unsigned,unsigned,std::array<float,2>>,std::shared_ptr<const Scene::MeshDescriptor>> built; // A few hundred at most; only the owner of the scene comes here.
	auto &mesh=built[{kind,step,white}];
	if(!mesh) {
		Cloud cloud(white);const unsigned seed=kind*1000+1;
		switch(e.kind) {
			case EffectClass::ChimneySmoke:Column(cloud,t,9,1.05f,.55f,.055f,.20f,.62f,ASH,Mix(ASH,STEAM,.45f),seed);break;
			case EffectClass::BreakdownSmoke:Column(cloud,t,6,.42f,.14f,.028f,.095f,.72f,SOOT,ASH,seed);break;
			case EffectClass::SteamSmoke:Billow(cloud,t,.035f,.15f,.60f,STEAM,STEAM,seed);break;
			case EffectClass::DieselSmoke:Billow(cloud,t,.026f,.12f,.66f,DIESEL,ASH,seed);break;
			case EffectClass::CopperMineSmoke:Billow(cloud,t,.05f,.19f,.55f,DUST,Mix(DUST,STEAM,.3f),seed);break;
			case EffectClass::ElectricSpark:Sparks(cloud,t,seed);break;
			case EffectClass::ExplosionLarge:Explosion(cloud,t,.62f,16,seed);break;
			case EffectClass::ExplosionSmall:Explosion(cloud,t,.32f,11,seed);break;
			default:Billow(cloud,t,.055f,.21f,.80f,SOOT,ASH,seed);if(e.kind==EffectClass::CrashSmoke && t<.4f)cloud.Add({{0,0,0},.06f*(1-t),.8f*(1-t/.4f),EMBER,FLAME,1,seed+70});break;
		}
		mesh=std::move(cloud.mesh);
	}
	if(mesh->indices.empty())return {};
	out.mesh=mesh;return out;
}
}
