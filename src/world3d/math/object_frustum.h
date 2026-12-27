/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_MATH_OBJECT_FRUSTUM_H
#define WORLD3D_MATH_OBJECT_FRUSTUM_H
#include "types.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
namespace World3D {
/** Conservative bounds admission with ZeroToOne clip depth. */
/** Band slack as a fraction of the view's own depth per unit of margin.
 * The lateral widening below is already angular, so it scales with distance on its own;
 * this covers only the apex wedge a translating camera opens, and scales with the view
 * so a close camera does not receive the band of a distant one. */
inline constexpr double AdmissionSlackFraction=.025;
class ObjectFrustum {
	std::array<std::array<double,4>,6> planes{};
	std::array<double,6> tolerances{};
	bool enabled=false;
public:
	/** @param margin Fraction of the clip volume admitted beyond the exact view, 0 for the exact frustum. */
	static std::optional<ObjectFrustum> Build(const std::optional<Mat4> &matrix,double margin=0) {
		ObjectFrustum result;if(!matrix)return result;
		if(!IsFinite(*matrix) || !(margin>=0) || !std::isfinite(margin))return {};
		const auto &m=matrix->values;result.enabled=true;const double widened=1+margin;
		for(size_t i=0;i<4;++i){
			const double w=double(m[i*4+3])*widened;
			result.planes[0][i]=w+m[i*4];result.planes[1][i]=w-m[i*4];
			result.planes[2][i]=w+m[i*4+1];result.planes[3][i]=w-m[i*4+1];
			result.planes[4][i]=double(m[i*4+2])+double(m[i*4+3])*margin;result.planes[5][i]=w-m[i*4+2];
		}
		// The widening above is angular and vanishes at the apex, so the band adds a slack
		// measured in the view's own depth rather than in fixed world units.
		double slack=0;
		if(margin>0){const auto corners=Corners(*matrix);if(!corners)return {};
			const auto centre=[&](size_t first){Vec3 c{};for(size_t i=first;i<first+4;++i){c.x+=(*corners)[i].x/4;c.y+=(*corners)[i].y/4;c.z+=(*corners)[i].z/4;}return c;};
			const auto near_centre=centre(0),far_centre=centre(4);
			const double depth=std::hypot(double(far_centre.x)-near_centre.x,double(far_centre.y)-near_centre.y,double(far_centre.z)-near_centre.z);
			if(!std::isfinite(depth))return {};
			slack=margin*depth*AdmissionSlackFraction;
		}
		for(size_t i=0;i<result.planes.size();++i){auto &p=result.planes[i];const double length=std::hypot(p[0],p[1],p[2]);if(length==0 || !std::isfinite(length))return {};p[3]+=slack*length;result.tolerances[i]=length*1e-6;}
		return result;
	}
	bool Unrestricted() const {return !this->enabled;}
	bool Intersects(const Bounds3 &bounds) const {
		if(!this->enabled)return true;
		for(size_t i=0;i<this->planes.size();++i){const auto &p=this->planes[i];const double maximum=p[0]*(p[0]>=0?bounds.max.x:bounds.min.x)+p[1]*(p[1]>=0?bounds.max.y:bounds.min.y)+p[2]*(p[2]>=0?bounds.max.z:bounds.min.z)+p[3];if(maximum< -this->tolerances[i])return false;}
		return true;
	}
	/** Exact clip-volume corners in world space; empty when the matrix is not invertible. */
	static std::optional<std::array<Vec3,8>> Corners(const Mat4 &matrix) {
		if(!IsFinite(matrix))return {};
		std::array<double,16> inverse{};const auto &m=matrix.values;
		const auto cofactor=[&](size_t row,size_t column){
			std::array<double,9> minor{};size_t at=0;
			for(size_t r=0;r<4;++r){if(r==row)continue;for(size_t c=0;c<4;++c){if(c==column)continue;minor[at++]=m[r*4+c];}}
			const double determinant=minor[0]*(minor[4]*minor[8]-minor[5]*minor[7])-minor[1]*(minor[3]*minor[8]-minor[5]*minor[6])+minor[2]*(minor[3]*minor[7]-minor[4]*minor[6]);
			return ((row+column)%2?-1.:1.)*determinant;
		};
		for(size_t r=0;r<4;++r)for(size_t c=0;c<4;++c)inverse[c*4+r]=cofactor(r,c); // Transposed cofactors are the adjugate.
		double determinant=0;for(size_t c=0;c<4;++c)determinant+=double(m[c])*inverse[c*4];
		if(determinant==0 || !std::isfinite(determinant))return {};
		for(auto &value:inverse)value/=determinant;
		std::array<Vec3,8> corners{};size_t at=0;
		for(const double z:{0.,1.})for(const double y:{-1.,1.})for(const double x:{-1.,1.}){
			std::array<double,4> p{};
			for(size_t row=0;row<4;++row)p[row]=inverse[0*4+row]*x+inverse[1*4+row]*y+inverse[2*4+row]*z+inverse[3*4+row];
			if(p[3]==0 || !std::isfinite(p[3]))return {};
			corners[at++]={float(p[0]/p[3]),float(p[1]/p[3]),float(p[2]/p[3])};
		}
		if(!std::ranges::all_of(corners,[](Vec3 c){return IsFinite(c);}))return {};
		return corners;
	}
	/** True when every point is admitted, so an admitted set built for this frustum still covers them. */
	bool Contains(const std::array<Vec3,8> &points) const {
		if(!this->enabled)return true;
		for(size_t i=0;i<this->planes.size();++i){const auto &p=this->planes[i];
			for(const auto point:points)if(p[0]*point.x+p[1]*point.y+p[2]*point.z+p[3]< -this->tolerances[i])return false;}
		return true;
	}
};
}
#endif
