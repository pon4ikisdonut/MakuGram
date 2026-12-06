/*
This file is part of MakuGram,
a custom Telegram Desktop client fork.
*/
#pragma once

class ChannelData;
class HistoryItem;
class PeerData;

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionNavigation;
} // namespace Window

namespace MakuGram {

[[nodiscard]] bool CanBanMessageAuthor(not_null<HistoryItem*> item);

void ConfirmBanMessageSenders(
	not_null<Window::SessionNavigation*> navigation,
	not_null<Main::Session*> session,
	const MessageIdsList &ids,
	Fn<void()> doneCallback = nullptr);

void ShowBanExceptSelectedBox(
	not_null<Window::SessionNavigation*> navigation,
	not_null<ChannelData*> channel);

} // namespace MakuGram
