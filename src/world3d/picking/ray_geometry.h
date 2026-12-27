/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_RAY_GEOMETRY_H
#define WORLD3D_PICKING_RAY_GEOMETRY_H
#include "pick_result.h"
#include "../math/screen_ray.h"
namespace World3D::Picking {
inline bool ValidPickRay(const Ray3 &ray) {
	const double length=double(ray.direction.x)*ray.direction.x+double(ray.direction.y)*ray.direction.y+double(ray.direction.z)*ray.direction.z;
	return IsFinite(ray.origin) && IsFinite(ray.direction) && std::abs(length-1)<=PickEpsilon;
}
inline double Axis(Vec3 p,unsigned axis) { return axis==0?p.x:axis==1?p.y:p.z; }
struct BoundsRayHit {double distance;Vec3 normal;};
/** Inclusive finite slabs. Inside starts at zero with an opposite-ray normal;
 * entry faces are selected before rounding the hit point. Exact ties use XYZ. */
inline std::optional<BoundsRayHit> RayBoundsIntersection(const Ray3 &ray,const Bounds3 &bounds)
{
	double low=0,high=PickMaximumDistance;Vec3 normal{-ray.direction.x,-ray.direction.y,-ray.direction.z};bool entry_face=false;
	for(unsigned axis=0;axis<3;++axis) {
		const double origin=Axis(ray.origin,axis),direction=Axis(ray.direction,axis),a=Axis(bounds.min,axis),b=Axis(bounds.max,axis);
		if(direction==0) {if(origin<a || origin>b)return {};continue;}
		double near=(a-origin)/direction,far=(b-origin)/direction;if(near>far)std::swap(near,far);
		if(near>low || (near==low && !entry_face)) {low=near;entry_face=true;normal={};if(axis==0)normal.x=direction>0?-1:1;else if(axis==1)normal.y=direction>0?-1:1;else normal.z=direction>0?-1:1;}
		high=std::min(high,far);if(low>high)return {};
	}return BoundsRayHit{low,normal};
}
inline std::optional<double> RayBoundsEntry(const Ray3 &ray,const Bounds3 &bounds)
{
	const auto hit=RayBoundsIntersection(ray,bounds);return hit?std::optional<double>(hit->distance):std::nullopt;
}
struct TriangleRayHit { double distance;Vec3 point,normal;std::array<double,3> barycentric{}; };
/** Exact indexed facet,front face only; no packed/smoothed normal approximation. */
inline std::optional<TriangleRayHit> RayTriangle(const Ray3 &ray,Vec3 a,Vec3 b,Vec3 c)
{
	const std::array<double,3> ab{double(b.x)-a.x,double(b.y)-a.y,double(b.z)-a.z},ac{double(c.x)-a.x,double(c.y)-a.y,double(c.z)-a.z},offset{double(ray.origin.x)-a.x,double(ray.origin.y)-a.y,double(ray.origin.z)-a.z};
	const std::array<double,3> p{ray.direction.y*ac[2]-ray.direction.z*ac[1],ray.direction.z*ac[0]-ray.direction.x*ac[2],ray.direction.x*ac[1]-ray.direction.y*ac[0]};
	const double determinant=ab[0]*p[0]+ab[1]*p[1]+ab[2]*p[2];if(determinant<=1e-12)return {};
	const double u=(offset[0]*p[0]+offset[1]*p[1]+offset[2]*p[2])/determinant;
	const std::array<double,3> q{offset[1]*ab[2]-offset[2]*ab[1],offset[2]*ab[0]-offset[0]*ab[2],offset[0]*ab[1]-offset[1]*ab[0]};
	const double v=(ray.direction.x*q[0]+ray.direction.y*q[1]+ray.direction.z*q[2])/determinant;
	if(u< -1e-12 || v< -1e-12 || u+v>1+1e-12)return {};
	const double t=(ac[0]*q[0]+ac[1]*q[1]+ac[2]*q[2])/determinant;if(t<0 || t>PickMaximumDistance)return {};
	const double nx=ab[1]*ac[2]-ab[2]*ac[1],ny=ab[2]*ac[0]-ab[0]*ac[2],nz=ab[0]*ac[1]-ab[1]*ac[0],length=std::hypot(nx,ny,nz);
	return TriangleRayHit{t,{float(ray.origin.x+t*ray.direction.x),float(ray.origin.y+t*ray.direction.y),float(ray.origin.z+t*ray.direction.z)},{float(nx/length),float(ny/length),float(nz/length)},{1-u-v,u,v}};
}
}
#endif
