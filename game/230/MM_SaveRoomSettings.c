/* Included by the player client's Options > Connection page. */
static APSaveRoom s_roomDraft;
static int s_roomSoloView, s_roomClearConfirm, s_roomReadable;
static const char *s_roomNotice;
static ConfigEntry s_roomFields[] = {
	{"Connection", "uri", "Server", CFG_STRING, s_roomDraft.server, 0, sizeof s_roomDraft.server, 0},
	{"Connection", "slot", "AP player", CFG_STRING, s_roomDraft.player, 0, sizeof s_roomDraft.player, 0},
	{"Connection", "password", "Password", CFG_STRING, s_roomDraft.password, 0, sizeof s_roomDraft.password, 0},
};

static void SaveRoom_Select(int row)
{
	s_settingsRoomRow = row;
	memset(&s_roomDraft, 0, sizeof s_roomDraft);
	s_roomReadable = AP_SaveRoom_Read(row, &s_roomDraft);
	s_roomSoloView = s_roomDraft.kind == AP_SAVE_ROOM_SOLO;
	s_roomClearConfirm = 0;
	s_roomNotice = s_roomReadable ? NULL : "Could not read this card's room settings.";
}

void MM_ConfigOpenSaveRoom(int row, struct RectMenu *parent)
{
	int sec;
	if (row < 0 || row >= AP_SAVE_ROOM_COUNT) return;
	MM_ConfigOpen(parent);
	if (!s_numSections) BuildSectionMap();
	for (sec = 0; sec < s_numSections; ++sec)
		if (!strcmp(s_sectionName[sec], "Connection")) break;
	if (sec == s_numSections) return;
	s_currentSection = sec;
	s_roomReturn = parent;
	SaveRoom_Select(row);
}

enum {
	SAVE_ROOM_LABEL_X = CONN_ROW_X + 8,
	SAVE_ROOM_VALUE_X = 0xc0,
	SAVE_ROOM_TEXT_RIGHT = CONN_ROW_X + CONN_ROW_W - 8
};

static int SaveRoom_ValueX(const char *label)
{
	const int afterLabel = SAVE_ROOM_LABEL_X + DecalFont_GetLineWidth((char *)label, FONT_SMALL) + 12;
	return afterLabel > SAVE_ROOM_VALUE_X ? afterLabel : SAVE_ROOM_VALUE_X;
}

static void SaveRoom_DrawRow(int index, int selected, const char *label, const char *value, uint32_t *ot)
{
	const int y = CONN_ROW_START_Y + index * CONN_ROW_SPACING;
	DecalFont_DrawLineOT((char *)label, SAVE_ROOM_LABEL_X, y, FONT_SMALL, ORANGE, ot);
	if (value)
	{
		const int x = SaveRoom_ValueX(label);
		DecalFont_DrawLineBox(value, x, y, SAVE_ROOM_TEXT_RIGHT - x, FONT_SMALL, WHITE,
			selected == index && !s_connEditing ? TEXT_MARQUEE : TEXT_ELLIPSIS, TEXT_SLOT_CONNECTION, ot);
	}
	if (selected == index)
	{
		RECT box = {CONN_ROW_X, y - 2, CONN_ROW_W, CONN_ROW_H};
		CTR_Box_DrawClearBox(&box, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot);
	}
}

static void SaveRoom_Frame(struct RectMenu *menu, uint32_t *ot, struct GamepadBuffer *pad, int soloClosed)
{
	const int active = SelectProfile_ActiveRoomRow();
	char value[256], connectLabel[80];
	if (s_settingsRoomRow < 0) SaveRoom_Select(active < 0 ? 0 : active);
	if (soloClosed) SaveRoom_Select(s_settingsRoomRow);
	const int connect = s_roomSoloView ? 3 : 5;
	const int clear = connect + 1, privacy = clear + 1;
	const int tapped = pad->buttonsTapped;
	const int confirm = tapped & (BTN_CROSS | BTN_CIRCLE);
	const int commit = s_roomEditing && NativeText_Result() != 2;
	const int resolved = TextEdit_Update();
	if (resolved && s_roomEditing)
	{
		s_roomEditing = 0;
		/* TextEdit_Update restores the original bytes for keyboard and pad cancels. */
		if (commit && strcmp((char *)s_connEditEntry->valuePtr, s_connBackup))
		{
			s_roomDraft.kind = AP_SAVE_ROOM_HOSTED;
			s_roomDraft.roomId[0] = 0;
			if (!AP_SaveRoom_Write(s_settingsRoomRow, &s_roomDraft))
			{
				SaveRoom_Select(s_settingsRoomRow);
				s_roomNotice = "Could not save the connection.";
			}
		}
	}
	if (!s_connEditing && !resolved && !soloClosed)
	{
		if (tapped & (BTN_UP | BTN_DOWN))
		{
			menu->rowSelected = (menu->rowSelected + ((tapped & BTN_UP) ? privacy : 1)) % (privacy + 1);
			s_roomClearConfirm = 0;
			DecalFont_ResetLineBox(TEXT_SLOT_CONNECTION);
		}
		const int selected = menu->rowSelected;
		if (selected == 0 && (confirm || (tapped & (BTN_LEFT | BTN_RIGHT))))
			SaveRoom_Select((s_settingsRoomRow + ((tapped & BTN_LEFT) ? 3 : 1)) % AP_SAVE_ROOM_COUNT);
		else if (selected == 1 && (confirm || (tapped & (BTN_LEFT | BTN_RIGHT))))
		{
			s_roomSoloView = !s_roomSoloView;
			if (!s_roomSoloView && s_roomDraft.kind == AP_SAVE_ROOM_SOLO)
				s_roomDraft.player[0] = 0;
		}
		else if (s_roomReadable && confirm)
		{
			if (s_roomSoloView && selected == 2)
			{
				MM_Solo_OpenForSave(s_settingsRoomRow);
				return;
			}
			if (!s_roomSoloView && selected >= 2 && selected < connect)
			{
				s_roomEditing = 1;
				TextEdit_Begin(&s_roomFields[selected - 2], selected, CONN_ROW_START_Y + selected * CONN_ROW_SPACING - 2);
			}
			else if (selected == connect && active == s_settingsRoomRow)
			{
				if ((s_roomDraft.kind == AP_SAVE_ROOM_HOSTED && s_roomDraft.server[0] && s_roomDraft.player[0]) ||
				    s_roomDraft.kind == AP_SAVE_ROOM_SOLO)
					SelectProfile_ReconnectActive(active);
			}
			else if (selected == clear)
			{
				if (s_roomClearConfirm)
				{
					APSaveRoom empty = {0};
					if (AP_SaveRoom_Write(s_settingsRoomRow, &empty)) SaveRoom_Select(s_settingsRoomRow);
					else s_roomNotice = "Could not clear this room.";
					s_roomClearConfirm = 0;
				}
				else s_roomClearConfirm = 1;
			}
			else if (selected == privacy && !AP_SaveRoom_SetShowAddress(!AP_SaveRoom_ShowAddress()))
				s_roomNotice = "Could not save the address preference.";
		}
	}
	const int sel = menu->rowSelected;
	DecalFont_DrawLineOT("Connection", 0x100, 0x18, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);
	char profile[96];
	SelectProfile_RoomProfileLabel(s_settingsRoomRow, profile, sizeof profile);
	snprintf(value, sizeof value, "< %d >  %s", s_settingsRoomRow + 1, profile);
	SaveRoom_DrawRow(0, sel, "Save slot", value, ot);
	SaveRoom_DrawRow(1, sel, "Room", s_roomSoloView ? "Play Solo seed" : "Hosted room", ot);
	if (s_roomSoloView)
	{
		AP_SaveRoom_Describe(s_settingsRoomRow, value, sizeof value);
		SaveRoom_DrawRow(2, sel, "Choose seed", value, ot);
	}
	else for (int i = 0; i < 3; ++i)
	{
		const int editing = s_connEditing && sel == i + 2;
		const int valueX = SaveRoom_ValueX(s_roomFields[i].label);
		const int width = SAVE_ROOM_TEXT_RIGHT - valueX;
		int start = 0;
		Conn_FormatValue(s_roomFields[i].valuePtr, i == 2, editing, value, sizeof value);
		while (editing && value[start] && DecalFont_GetLineWidth(value + start, FONT_SMALL) > width) ++start;
		SaveRoom_DrawRow(i + 2, sel, s_roomFields[i].label, value + start, ot);
		if (i == 1)
		{
			int markWidth = width;
			int shift = !editing && sel == 3 ? DecalFont_LineBoxOffset(value, width, FONT_SMALL, TEXT_SLOT_CONNECTION) : 0;
			if (sel != 3 && DecalFont_GetLineWidth(value, FONT_SMALL) > width)
				markWidth = DecalFont_GetLineWidthStrlen(value, DecalFont_LineBoxPrefixLen(value, width, FONT_SMALL), FONT_SMALL);
			Conn_DrawSlotCaseMarks(s_roomDraft.player + start, valueX, CONN_ROW_START_Y + 3 * CONN_ROW_SPACING, shift, markWidth, ot);
		}
	}
	if (active == s_settingsRoomRow) snprintf(connectLabel, sizeof connectLabel, "Connect");
	else snprintf(connectLabel, sizeof connectLabel, "Connects when Slot %d loads", s_settingsRoomRow+1);
	SaveRoom_DrawRow(connect, sel, connectLabel, NULL, ot);
	SaveRoom_DrawRow(clear, sel, s_roomClearConfirm ? "Confirm clear room?" : "Clear room", NULL, ot);
	SaveRoom_DrawRow(privacy, sel, "Show server on Load", AP_SaveRoom_ShowAddress() ? "Yes" : "No", ot);
	if (s_connEditing) TextEdit_DrawHint(0xc7, ot);
	else
	{
		const char *line = s_roomNotice ? s_roomNotice : AP_Net_StatusLine();
		const char *noticeFirst, *noticeSecond;
		if (!s_roomNotice && AP_ConnUpdateNoticeActive() && !Conn_RoomVersionDivider(line))
		{
			AP_DrawConnUpdateNotice(ot, 0x100, 0xae, 12);
			return;
		}
		if (!Config_FromHub() && !s_roomNotice && AP_LinkRegNotice(&noticeFirst, &noticeSecond))
		{
			DecalFont_DrawLineOT((char *)noticeFirst, 0x100, 0xc4, FONT_SMALL, JUSTIFY_CENTER | ORANGE, ot);
			DecalFont_DrawLineOT((char *)noticeSecond, 0x100, 0xd2, FONT_SMALL, JUSTIFY_CENTER | ORANGE, ot);
			return;
		}
		if (strlen(line) > CONN_STATUS_INLINE_MAX)
			Conn_DrawLongStatus(line, 0xae, 0x38, 12, 2, Conn_RoomVersionDivider(line), ot);
		else
			DecalFont_DrawLineOT((char *)line, 0x38, 0xb2, FONT_SMALL, WHITE, ot);
	}
}
