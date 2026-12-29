		auto &Track = CDemoCameraTrack::Get();
		CUIRect Toggle;
		NameBar.VSplitRight(100.f, &NameBar, &Toggle);
		static CButtonContainer s_CameraPanel;
		if(DoButton_Menu(&s_CameraPanel, Localize("Camera"), Track.m_Open, &Toggle))
		{
			Track.m_Open = !Track.m_Open;
			Track.m_Dirty = false;
		}
		if(Track.m_Open)
		{
			CUIRect Panel{std::clamp(DemoControlsDragRect.x, 0.f, std::max(0.f, MainView.w - DemoControlsDragRect.w)),
				DemoControlsDragRect.y >= 146.f ? DemoControlsDragRect.y - 146.f : DemoControlsDragRect.y + DemoControlsDragRect.h + 4.f, DemoControlsDragRect.w, 142.f};
			const CUIRect Bounds = Panel;
			Panel.Draw(ColorRGBA(0.055f, 0.065f, 0.085f, 0.94f), IGraphics::CORNER_ALL, 9.f);
			Panel.Margin(8.f, &Panel);
			CUIRect Row;
			auto NextRow = [&]() {
				Panel.HSplitTop(21.f, &Row, &Panel);
				if(Panel.h >= 5.f)
					Panel.HSplitTop(5.f, nullptr, &Panel);
			};
			static CButtonContainer s_aButtons[18];
			auto ButtonAt = [&](int Id, const char *pText, bool Active, float Width) {
				CUIRect Area;
				Row.VSplitLeft(Width, &Area, &Row);
				Area.VMargin(2.f, &Area);
				if(Id == 1 && !Track.m_vKeys.empty())
					Ui()->DoToolTip(&s_aButtons[Id], &Area, Localize("Choose camera space before adding keys"));
				return DoButton_Menu(&s_aButtons[Id], pText, Active, &Area);
			};
			auto &K = Track.m_Edit;
			auto &Keys = Track.m_vKeys;
			auto It = Track.Lower((float)K.m_Tick);
			const bool AtKey = It != Keys.end() && It->m_Tick == K.m_Tick;
			NextRow();
			if(ButtonAt(0, Localize("Animation"), Track.m_Enabled, 105.f))
			{
				Track.m_Enabled = !Track.m_Enabled;
				Track.m_Dirty = false;
				Track.Save(Storage());
			}
			if(ButtonAt(1, Track.m_Map ? Localize("Map") : Localize("Follow tee"), Track.m_Map, 114.f) && Keys.empty())
			{
				Track.m_Map = !Track.m_Map;
				Track.m_Dirty = false;
				Track.Save(Storage());
			}
			auto Jump = [&](int Tick) {
				DemoPlayer()->Pause();
				Track.m_Dirty = false;
				GameClient()->m_Particles.OnReset();
				GameClient()->m_Sounds.OnReset();
				GameClient()->m_SuppressEvents = true;
				DemoPlayer()->SeekCameraTick(pInfo->m_FirstTick + Tick);
				GameClient()->m_SuppressEvents = false;
			};
			if(ButtonAt(2, "<", false, 32.f) && It != Keys.begin())
				Jump((It - 1)->m_Tick);
			auto Next = AtKey ? It + 1 : It;
			if(ButtonAt(3, ">", false, 32.f) && Next != Keys.end())
				Jump(Next->m_Tick);
			char aStatus[128];
			str_format(aStatus, sizeof(aStatus), "%02d:%05.2f    /    %d %s   %s", K.m_Tick / 3000, (K.m_Tick % 3000) / 50.f,
				(int)Keys.size(), Localize("Keyframes"), Track.m_Error ? Localize("Save failed") : Track.m_Dirty ? "*" : Localize("Drag with RMB"));
			Ui()->DoLabel(&Row, aStatus, 12.f, TEXTALIGN_MC);
			auto Change = [&]() {
				DemoPlayer()->Pause();
				Track.m_Dirty = true;
				if(!Track.m_Enabled)
				{
					Track.m_Enabled = true;
					Track.Save(Storage());
				}
			};
			// Drag the scene in screen coordinates. Keep the same point under
			// the pointer at any aspect ratio and scale.
			if(Ui()->MouseButtonClicked(1))
				Track.m_Dragging = !Ui()->MouseHovered(&Bounds) && !Ui()->MouseHovered(&DemoControlsDragRect) && !Ui()->IsPopupOpen();
			if(!Ui()->MouseButton(1))
				Track.m_Dragging = false;
			if(Track.m_Dragging)
			{
				Change();
				float Width, Height;
				GameClient()->m_AspectRatio.BeginCursorGameAspect();
				Graphics()->CalcScreenParams(Graphics()->ScreenAspect(), CCamera::ZoomStepsToValue(K.m_Scale - 10.f), &Width, &Height);
				GameClient()->m_AspectRatio.EndCursorGameAspect();
				K.m_Pos.x -= Ui()->MouseDeltaX() * Width / MainView.w;
				K.m_Pos.y -= Ui()->MouseDeltaY() * Height / MainView.h;
			}
			static int s_aSliders[3];
			for(int i = 0; i < 3; ++i)
			{
				NextRow();
				float &Value = i == 0 ? K.m_Pos.x : i == 1 ? K.m_Pos.y : K.m_Scale;
				const float Origin = i == 2 ? 10.5f : Track.m_Map ? (i == 0 ? Track.m_Base.x : Track.m_Base.y) : 0.f;
				const float Range = i == 2 ? 23.5f : 32768.f;
				const float Step = i == 2 ? 0.1f : 1.f;
				CUIRect Label, Slider;
				Row.VSplitLeft(146.f, &Label, &Row);
				char aValue[96];
				if(i == 2)
					str_format(aValue, sizeof(aValue), "%s   %.2f", Localize("Default zoom"), Value);
				else
					str_format(aValue, sizeof(aValue), "%s   %.1f", i == 0 ? "X" : "Y", Value);
				Ui()->DoLabel(&Label, aValue, 12.f, TEXTALIGN_ML);
				float Updated = Value;
				if(ButtonAt(4 + i * 2, "-", false, 28.f))
					Updated -= Step;
				Row.VSplitLeft(Row.w - 64.f, &Slider, &Row);
				Slider.VMargin(6.f, &Slider);
				const float Normal = std::clamp((Value - Origin) / Range, -1.f, 1.f);
				const float Before = 0.5f + 0.5f * (i == 2 ? Normal : std::cbrt(Normal));
				const float After = Ui()->DoScrollbarH(&s_aSliders[i], &Slider, Before);
				if(After != Before)
				{
					const float T = After * 2.f - 1.f;
					Updated = Origin + Range * (i == 2 ? T : T * T * T);
				}
				if(ButtonAt(5 + i * 2, "+", false, 28.f))
					Updated += Step;
				if(ButtonAt(10 + i, "R", false, 36.f))
					Updated = i == 2 ? (float)g_Config.m_ClDefaultZoom : Origin;
				if(Updated != Value)
				{
					Change();
					Value = std::clamp(Updated, Origin - Range, Origin + Range);
				}
			}
			NextRow();
			const bool EaseShortcut = Input()->KeyPress(KEY_F9) && !GameClient()->m_GameConsole.IsActive();
			if(ButtonAt(13, K.m_Ease ? "F9   Easy Ease" : "F9   Linear", K.m_Ease, 132.f) || EaseShortcut)
			{
				Change();
				K.m_Ease = EaseShortcut || !K.m_Ease;
				if(AtKey)
				{
					It->m_Ease = K.m_Ease;
					Track.m_Dirty = K.m_Pos != It->m_Pos || K.m_Scale != It->m_Scale;
					Track.Save(Storage());
				}
			}
			CUIRect Graph;
			Row.VSplitLeft(85.f, &Graph, &Row);
			for(int j = 0; j <= 38; ++j)
			{
				const float T = j / 38.f;
				const float Y = K.m_Ease ? T * T * (3.f - 2.f * T) : T;
				CUIRect Dot{Graph.x + 4 + j * 2.f, Graph.y + 18 - 17 * Y, 2.f, 2.f};
				Dot.Draw(ColorRGBA(1, 0.72f, 0.2f, 1), 0, 0);
			}
			if(ButtonAt(14, AtKey ? Localize("Update key") : Localize("Add key"), AtKey, 150.f))
			{
				Change();
				if(AtKey)
					*It = K;
				else
					Keys.insert(It, K);
				Track.m_Dirty = false;
				Track.Save(Storage());
			}
			else if(ButtonAt(15, Localize("Delete key"), false, 120.f) && AtKey)
			{
				Keys.erase(It);
				Track.m_Dirty = false;
				Track.Save(Storage());
			}
			if(ButtonAt(16, Localize("Cancel"), false, Row.w))
				Track.m_Dirty = false;
		}
