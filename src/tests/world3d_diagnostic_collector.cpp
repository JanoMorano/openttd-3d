/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/scene/diagnostic_collector.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Scene;
TEST_CASE("W08-012 repeated missing assets emit one detail and exact independent aggregates")
{
	DiagnosticCollector collector; const Backend::Error missing(Backend::ErrorCategory::MissingResource,"missing train mesh");
	size_t details=0;
	for (int i=0;i<10000;++i) { const auto notice=collector.Report("train",7,missing,DiagnosticSeverity::Recoverable); if (notice.detail) { ++details; CHECK(notice.detail->Message()=="missing train mesh"); } }
	CHECK(details==1); CHECK(collector.Summary("train",7).total==10000); CHECK(collector.Summary("train",7).suppressed==9999);
	CHECK(collector.Report("train",8,missing,DiagnosticSeverity::Recoverable).detail.has_value());
	CHECK(collector.Report("road",7,missing,DiagnosticSeverity::Recoverable).detail.has_value());
	collector.Reload("train"); CHECK(collector.Summary("train",7).total==0); CHECK(collector.Summary("train",8).total==0); CHECK(collector.Summary("road",7).total==1);
	CHECK(collector.Report("train",7,missing,DiagnosticSeverity::Recoverable).detail.has_value()); CHECK(collector.Summary("train",7).total==1);
}
TEST_CASE("W08-012 fatal errors are never suppressed even after recoverable duplicates")
{
	DiagnosticCollector collector; Backend::Error error(Backend::ErrorCategory::DeviceLost,"device gone");
	collector.Report("device",1,error,DiagnosticSeverity::Recoverable); collector.Report("device",1,error,DiagnosticSeverity::Recoverable);
	for (int i=0;i<3;++i) { const auto notice=collector.Report("device",1,error,DiagnosticSeverity::Fatal); REQUIRE(notice.detail); CHECK(notice.detail->Category()==Backend::ErrorCategory::DeviceLost); CHECK(notice.detail->Message()=="device gone"); }
	CHECK(collector.Summary("device",1).total==5); CHECK(collector.Summary("device",1).suppressed==1);
}
