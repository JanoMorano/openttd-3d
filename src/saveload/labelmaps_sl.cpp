/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file labelmaps_sl.cpp Code handling saving and loading of rail type label mappings. */

#include "../stdafx.h"

#include "saveload.h"
#include "compat/labelmaps_sl_compat.h"

#include "saveload_internal.h"
#include "../rail.h"
#include "../road.h"
#include "../newgrf_railtype.h"
#include "../newgrf_roadtype.h"

#include "../safeguards.h"

extern std::vector<LabelObject<RailTypeLabel>> _railtype_list;
extern std::vector<LabelObject<RoadTypeLabel>> _roadtype_list;

/**
 * Turn a label around when the savegame has it written backwards.
 * Version 367 was also used by our own builds before 16.0, which still had the old direction;
 * they are told apart by the first type, which is always the same.
 * @param label The label as read from the savegame.
 * @param first The label of the first type of the base game.
 * @param reversed Whether this list is backwards; decided at the first entry.
 */
template <typename T>
static void FixLabelOrientation(T &label, const T &first, std::optional<bool> &reversed)
{
	T turned = label;
	std::ranges::reverse(turned);
	if (!reversed.has_value()) reversed = IsSavegameVersionBefore(SaveLoadVersion::LabelOrientationUnification) || (IsSavegameVersionBefore(SaveLoadVersion::DoubleEndedShips) && turned == first);
	if (*reversed) label = turned;
}

/** Perform rail type and road type conversion if necessary. */
void AfterLoadLabelMaps()
{
	ConvertRailTypes();
	ConvertRoadTypes();

	SetCurrentRailTypeLabelList();
	SetCurrentRoadTypeLabelList();
}

struct RAILChunkHandler : ChunkHandler {
	RAILChunkHandler() : ChunkHandler("RAIL", ChunkType::Table) {}

	static inline const SaveLoad description[] = {
		SaveLoad::Variable<VarFileType::Label>("label", SLE_OBJECT_ADDRESS(LabelObject<RailTypeLabel>, label)),
	};

	void Save() const override
	{
		SlTableHeader(description);

		LabelObject<RailTypeLabel> lo;
		for (RailType r : EnumRange(RAILTYPE_END)) {
			lo.label = GetRailTypeInfo(r)->label;

			SlSetArrayIndex(r);
			SlObject(&lo, description);
		}
	}

	void Load() const override
	{
		const std::vector<SaveLoad> slt = SlCompatTableHeader(description, _label_object_sl_compat);

		_railtype_list.reserve(RAILTYPE_END);

		LabelObject<RailTypeLabel> lo;
		std::optional<bool> reversed;

		while (SlIterateArray() != -1) {
			SlObject(&lo, slt);
			FixLabelOrientation(lo.label, RAILTYPE_LABEL_RAIL, reversed);
			_railtype_list.push_back(lo);
		}
	}
};

struct ROTTChunkHandler : ChunkHandler {
	ROTTChunkHandler() : ChunkHandler("ROTT", ChunkType::Table) {}

	static inline const SaveLoad description[] = {
		SaveLoad::Variable<VarFileType::Label>("label", SLE_OBJECT_ADDRESS(LabelObject<RoadTypeLabel>, label)),
		SaveLoad::Variable<VarFileType::U8>("subtype", SLE_OBJECT_ADDRESS(LabelObject<RoadTypeLabel>, subtype)),
	};

	void Save() const override
	{
		SlTableHeader(description);

		LabelObject<RoadTypeLabel> lo;
		for (RoadType r : EnumRange(ROADTYPE_END)) {
			const RoadTypeInfo *rti = GetRoadTypeInfo(r);
			lo.label = rti->label;
			lo.subtype = to_underlying(GetRoadTramType(r));

			SlSetArrayIndex(r);
			SlObject(&lo, description);
		}
	}

	void Load() const override
	{
		const std::vector<SaveLoad> slt = SlCompatTableHeader(description, _label_object_sl_compat);

		_roadtype_list.reserve(ROADTYPE_END);

		LabelObject<RoadTypeLabel> lo;
		std::optional<bool> reversed;

		while (SlIterateArray() != -1) {
			SlObject(&lo, slt);
			FixLabelOrientation(lo.label, ROADTYPE_LABEL_ROAD, reversed);
			_roadtype_list.push_back(lo);
		}
	}
};

static const RAILChunkHandler RAIL;
static const ROTTChunkHandler ROTT;

static const ChunkHandlerRef labelmaps_chunk_handlers[] = {
	RAIL,
	ROTT,
};

extern const ChunkHandlerTable _labelmaps_chunk_handlers(labelmaps_chunk_handlers);

