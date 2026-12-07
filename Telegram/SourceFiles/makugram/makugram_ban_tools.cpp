/*
This file is part of MakuGram,
a custom Telegram Desktop client fork.
*/
#include "makugram/makugram_ban_tools.h"

#include "api/api_chat_participants.h"
#include "apiwrap.h"
#include "base/flat_set.h"
#include "base/timer.h"
#include "boxes/peer_list_box.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "makugram/makugram_lang.h"
#include "makugram/makugram_settings.h"
#include "mtproto/sender.h"
#include "ui/boxes/confirm_box.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"

namespace MakuGram {
namespace {

constexpr auto kBanQueueIntervalMs = crl::time(120);

struct BanTarget {
	not_null<PeerData*> contextPeer;
	not_null<PeerData*> participant;
	ChatRestrictionsInfo currentRights;
};

struct BanQueueState : public std::enable_shared_from_this<BanQueueState> {
	explicit BanQueueState(not_null<Main::Session*> session)
	: session(session) {
	}

	void start(std::vector<BanTarget> items, Fn<void(int)> onFinished = nullptr) {
		targets = std::move(items);
		finishedCallback = std::move(onFinished);
		if (targets.empty()) {
			if (finishedCallback) {
				finishedCallback(0);
			}
			return;
		}
		auto self = shared_from_this();
		timer.setCallback([self] {
			self->step();
		});
		step();
		if (index < targets.size()) {
			timer.callEach(kBanQueueIntervalMs);
		}
	}

	void step() {
		if (index >= targets.size()) {
			timer.cancel();
			if (finishedCallback) {
				auto cb = std::move(finishedCallback);
				finishedCallback = nullptr;
				cb(bannedCount);
			}
			return;
		}
		const auto &target = targets[index++];
		if (const auto channel = target.contextPeer->asChannel()) {
			if (channel->canBanMembers()) {
				session->api().chatParticipants().kick(
					channel,
					target.participant,
					target.currentRights);
				++bannedCount;
			}
		} else if (const auto chat = target.contextPeer->asChat()) {
			if (chat->canBanMembers() && target.participant->isUser()) {
				session->api().chatParticipants().kick(
					chat,
					target.participant);
				++bannedCount;
			}
		}
		if (index >= targets.size()) {
			timer.cancel();
			if (finishedCallback) {
				auto cb = std::move(finishedCallback);
				finishedCallback = nullptr;
				cb(bannedCount);
			}
		}
	}

	const not_null<Main::Session*> session;
	std::vector<BanTarget> targets;
	std::size_t index = 0;
	int bannedCount = 0;
	Fn<void(int)> finishedCallback;
	base::Timer timer;
};

class BanExceptSearchController final : public PeerListSearchController {
public:
	explicit BanExceptSearchController(not_null<ChannelData*> channel);

	void searchQuery(const QString &query) override;
	bool isLoading() override;
	bool loadMoreRows() override;

private:
	void requestMore();

	const not_null<ChannelData*> _channel;
	MTP::Sender _api;
	QString _query;
	mtpRequestId _requestId = 0;
	int _offset = 0;
	bool _allLoaded = false;

};

BanExceptSearchController::BanExceptSearchController(
	not_null<ChannelData*> channel)
: _channel(channel)
, _api(&channel->session().mtp()) {
}

void BanExceptSearchController::searchQuery(const QString &query) {
	if (_query == query) {
		return;
	}
	_query = query;
	_api.request(base::take(_requestId)).cancel();
	_offset = 0;
	_allLoaded = false;
	if (!_query.isEmpty()) {
		requestMore();
	}
}

bool BanExceptSearchController::isLoading() {
	return (_requestId != 0);
}

bool BanExceptSearchController::loadMoreRows() {
	if (_query.isEmpty() || _requestId || _allLoaded) {
		return false;
	}
	requestMore();
	return true;
}

void BanExceptSearchController::requestMore() {
	const auto perPage = 100;
	_requestId = _api.request(MTPchannels_GetParticipants(
		_channel->inputChannel(),
		MTP_channelParticipantsSearch(MTP_string(_query)),
		MTP_int(_offset),
		MTP_int(perPage),
		MTP_long(0)
	)).done([=](const MTPchannels_ChannelParticipants &result) {
		_requestId = 0;
		result.match([&](const MTPDchannels_channelParticipants &data) {
			const auto &[availableCount, list] = Api::ChatParticipants::Parse(
				_channel,
				data);
			if (list.empty()) {
				_allLoaded = true;
			} else {
				_offset += int(list.size());
				if (_offset >= availableCount) {
					_allLoaded = true;
				}
			}
			for (const auto &participant : list) {
				if (participant.isCreatorOrAdmin() || participant.isKicked()) {
					continue;
				}
				if (const auto user = _channel->owner().userLoaded(
						participant.userId())) {
					if (!user->isSelf()) {
						delegate()->peerListSearchAddRow(user);
					}
				}
			}
			delegate()->peerListSearchRefreshRows();
		}, [&](const MTPDchannels_channelParticipantsNotModified &) {
			_allLoaded = true;
			delegate()->peerListSearchRefreshRows();
		});
	}).fail([=] {
		_requestId = 0;
		_allLoaded = true;
		delegate()->peerListSearchRefreshRows();
	}).send();
}

class BanExceptSelectedController final : public PeerListController {
public:
	BanExceptSelectedController(
		not_null<Window::SessionNavigation*> navigation,
		not_null<ChannelData*> channel);

	Main::Session &session() const override;
	void prepare() override;
	void rowClicked(not_null<PeerListRow*> row) override;
	void loadMoreRows() override;
	std::unique_ptr<PeerListRow> createSearchRow(
		not_null<PeerData*> peer) override;

	[[nodiscard]] bool allLoaded() const {
		return _allLoaded;
	}
	void fetchAllThen(Fn<void()> callback);
	[[nodiscard]] std::vector<BanTarget> collectTargetsExcept(
		const base::flat_set<PeerId> &keepIds) const;

private:
	void addParticipantRow(const Api::ChatParticipant &participant);

	const not_null<Window::SessionNavigation*> _navigation;
	const not_null<ChannelData*> _channel;
	MTP::Sender _api;

	mtpRequestId _loadRequestId = 0;
	int _offset = 0;
	bool _allLoaded = false;
	Fn<void()> _onAllLoadedCallback;
	std::vector<std::pair<not_null<UserData*>, ChatRestrictionsInfo>> _loadedParticipants;
	base::flat_set<UserId> _loadedIds;

};

BanExceptSelectedController::BanExceptSelectedController(
	not_null<Window::SessionNavigation*> navigation,
	not_null<ChannelData*> channel)
: PeerListController(std::make_unique<BanExceptSearchController>(channel))
, _navigation(navigation)
, _channel(channel)
, _api(&channel->session().mtp()) {
}

Main::Session &BanExceptSelectedController::session() const {
	return _channel->session();
}

void BanExceptSelectedController::prepare() {
	delegate()->peerListSetSearchMode(PeerListSearchMode::Enabled);
	delegate()->peerListSetTitle(rpl::single(MakuGram::Tr::Get(
		QString::fromUtf8("Забанить всех, кроме выбранных"),
		u"Ban all except selected"_q)));

	auto description = object_ptr<Ui::FlatLabel>(
		nullptr,
		MakuGram::Tr::Get(
			QString::fromUtf8("Выберите пользователей, которых нужно ОСТАВИТЬ. Все остальные участники (кроме админов и вас) будут забанены."),
			u"Select users to KEEP. All other members (except admins and you) will be banned."_q),
		st::membersAbout);
	delegate()->peerListSetDescription(std::move(description));

	loadMoreRows();
}

void BanExceptSelectedController::rowClicked(not_null<PeerListRow*> row) {
	delegate()->peerListSetRowChecked(
		row,
		!delegate()->peerListIsRowChecked(row));
}

std::unique_ptr<PeerListRow> BanExceptSelectedController::createSearchRow(
		not_null<PeerData*> peer) {
	if (const auto user = peer->asUser()) {
		if (!user->isSelf()) {
			return std::make_unique<PeerListRow>(user);
		}
	}
	return nullptr;
}

void BanExceptSelectedController::addParticipantRow(
		const Api::ChatParticipant &participant) {
	if (participant.isCreatorOrAdmin() || participant.isKicked()) {
		return;
	}
	const auto user = _channel->owner().userLoaded(participant.userId());
	if (!user || user->isSelf()) {
		return;
	}
	if (_loadedIds.emplace(user->id).second) {
		_loadedParticipants.emplace_back(user, participant.restrictions());
	}
	if (!delegate()->peerListFindRow(user->id.value)) {
		delegate()->peerListAppendRow(std::make_unique<PeerListRow>(user));
	}
}

void BanExceptSelectedController::loadMoreRows() {
	if (_loadRequestId || _allLoaded) {
		return;
	}

	const auto perPage = 200;
	_loadRequestId = _api.request(MTPchannels_GetParticipants(
		_channel->inputChannel(),
		MTP_channelParticipantsRecent(),
		MTP_int(_offset),
		MTP_int(perPage),
		MTP_long(0)
	)).done([=](const MTPchannels_ChannelParticipants &result) {
		_loadRequestId = 0;
		result.match([&](const MTPDchannels_channelParticipants &data) {
			const auto &[availableCount, list] = Api::ChatParticipants::Parse(
				_channel,
				data);
			for (const auto &participant : list) {
				addParticipantRow(participant);
			}
			if (list.empty()) {
				_allLoaded = true;
			} else {
				_offset += int(list.size());
				if (_offset >= availableCount || int(list.size()) < perPage) {
					_allLoaded = true;
				}
			}
		}, [&](const MTPDchannels_channelParticipantsNotModified &) {
			_allLoaded = true;
		});
		delegate()->peerListRefreshRows();

		if (_onAllLoadedCallback) {
			if (_allLoaded) {
				auto cb = base::take(_onAllLoadedCallback);
				cb();
			} else {
				loadMoreRows();
			}
		}
	}).fail([=] {
		_loadRequestId = 0;
		_allLoaded = true;
		delegate()->peerListRefreshRows();
		if (auto cb = base::take(_onAllLoadedCallback)) {
			cb();
		}
	}).send();
}

void BanExceptSelectedController::fetchAllThen(Fn<void()> callback) {
	if (_allLoaded) {
		callback();
		return;
	}
	_onAllLoadedCallback = std::move(callback);
	if (!_loadRequestId) {
		loadMoreRows();
	}
}

std::vector<BanTarget> BanExceptSelectedController::collectTargetsExcept(
		const base::flat_set<PeerId> &keepIds) const {
	auto result = std::vector<BanTarget>();
	result.reserve(_loadedParticipants.size());
	for (const auto &[user, restrictions] : _loadedParticipants) {
		if (!keepIds.contains(user->id)) {
			result.push_back(BanTarget{
				.contextPeer = _channel,
				.participant = user,
				.currentRights = restrictions,
			});
		}
	}
	return result;
}

} // namespace

bool CanBanMessageAuthor(not_null<HistoryItem*> item) {
	if (!Settings::instance().massBanSelectedMessages()) {
		return false;
	}
	const auto peer = item->history()->peer;
	const auto from = item->from();
	if (!from || from->isSelf() || from == peer) {
		return false;
	}
	if (const auto chat = peer->asChat()) {
		if (!chat->canBanMembers() || !from->isUser()) {
			return false;
		}
		if (chat->creator == peerToUser(from->id)) {
			return false;
		}
		return true;
	} else if (const auto channel = peer->asChannel()) {
		if (!channel->canBanMembers()) {
			return false;
		}
		if (channel->mgInfo && channel->mgInfo->creator == from->asUser()) {
			return false;
		}
		return true;
	}
	return false;
}

void ConfirmBanMessageSenders(
		not_null<Window::SessionNavigation*> navigation,
		not_null<Main::Session*> session,
		const MessageIdsList &ids,
		Fn<void()> doneCallback) {
	if (!Settings::instance().massBanSelectedMessages()) {
		return;
	}
	const auto owner = &session->data();
	auto seen = base::flat_set<std::pair<PeerId, PeerId>>();
	auto targets = std::vector<BanTarget>();
	targets.reserve(ids.size());
	for (const auto &fullId : ids) {
		const auto item = owner->message(fullId);
		if (!item || !CanBanMessageAuthor(item)) {
			continue;
		}
		const auto peer = item->history()->peer;
		const auto from = item->from();
		if (seen.emplace(peer->id, from->id).second) {
			targets.push_back(BanTarget{
				.contextPeer = peer,
				.participant = from,
				.currentRights = ChatRestrictionsInfo(),
			});
		}
	}
	if (targets.empty()) {
		return;
	}

	const auto count = int(targets.size());
	const auto text = MakuGram::Tr::Get(
		QString::fromUtf8("Забанить %1 чел. БЕЗ удаления их сообщений?").arg(count),
		u"Ban %1 user(s) WITHOUT deleting their messages?"_q.arg(count));
	const auto confirmText = MakuGram::Tr::Get(
		QString::fromUtf8("Забанить (%1)").arg(count),
		u"Ban (%1)"_q.arg(count));

	const auto weakNav = base::make_weak(navigation);
	navigation->uiShow()->show(Ui::MakeConfirmBox({
		.text = text,
		.confirmed = [
			weakNav,
			session,
			targets = std::move(targets),
			doneCallback = std::move(doneCallback)
		](Fn<void()> close) mutable {
			close();
			if (doneCallback) {
				doneCallback();
			}
			auto queue = std::make_shared<BanQueueState>(session);
			queue->start(std::move(targets), [weakNav](int banned) {
				if (const auto nav = weakNav.get()) {
					nav->showToast(MakuGram::Tr::Get(
						QString::fromUtf8("Забанено пользователей: %1 (сообщения сохранены)").arg(banned),
						u"Banned %1 user(s) (messages kept)"_q.arg(banned)));
				}
			});
		},
		.confirmText = confirmText,
		.confirmStyle = &st::attentionBoxButton,
	}));
}

void ShowBanExceptSelectedBox(
		not_null<Window::SessionNavigation*> navigation,
		not_null<ChannelData*> channel) {
	if (!channel->canBanMembers()) {
		navigation->showToast(tr::lng_cant_do_this(tr::now));
		return;
	}

	auto controllerOwned = std::make_unique<BanExceptSelectedController>(
		navigation,
		channel);
	const auto controller = controllerOwned.get();
	const auto weakNav = base::make_weak(navigation);
	const auto session = &channel->session();

	navigation->uiShow()->show(Box<PeerListBox>(
		std::move(controllerOwned),
		[=](not_null<PeerListBox*> box) {
			box->addButton(
				rpl::single(MakuGram::Tr::Get(
					QString::fromUtf8("Забанить остальных"),
					u"Ban others"_q)),
				[=] {
					const auto selected = box->collectSelectedRows();
					auto keepIds = base::flat_set<PeerId>();
					keepIds.reserve(selected.size());
					for (const auto &peer : selected) {
						keepIds.insert(peer->id);
					}
					const auto keptCount = int(keepIds.size());
					if (!controller->allLoaded()) {
						if (const auto nav = weakNav.get()) {
							nav->showToast(MakuGram::Tr::Get(
								QString::fromUtf8("Загружаем всех участников..."),
								u"Loading all participants..."_q));
						}
					}
					const auto weakBox = base::make_weak(box);
					controller->fetchAllThen([=] {
						auto targets = controller->collectTargetsExcept(keepIds);
						if (targets.empty()) {
							if (const auto nav = weakNav.get()) {
								nav->showToast(MakuGram::Tr::Get(
									QString::fromUtf8("Нет участников для бана"),
									u"No participants to ban"_q));
							}
							return;
						}
						const auto banCount = int(targets.size());
						const auto confirmMsg = MakuGram::Tr::Get(
							QString::fromUtf8("Забанить %1 участн., оставив %2 выбранных?").arg(banCount).arg(keptCount),
							u"Ban %1 member(s), keeping %2 selected?"_q.arg(banCount).arg(keptCount));
						const auto confirmBtn = MakuGram::Tr::Get(
							QString::fromUtf8("Забанить (%1)").arg(banCount),
							u"Ban (%1)"_q.arg(banCount));
						const auto nav = weakNav.get();
						if (!nav) {
							return;
						}
						nav->uiShow()->show(Ui::MakeConfirmBox({
							.text = confirmMsg,
							.confirmed = [
								weakNav,
								weakBox,
								session,
								targets = std::move(targets)
							](Fn<void()> close) mutable {
								close();
								if (const auto b = weakBox.get()) {
									b->closeBox();
								}
								auto queue = std::make_shared<BanQueueState>(session);
								queue->start(std::move(targets), [weakNav](int banned) {
									if (const auto nav = weakNav.get()) {
										nav->showToast(MakuGram::Tr::Get(
											QString::fromUtf8("Забанено участников: %1").arg(banned),
											u"Banned %1 member(s)"_q.arg(banned)));
									}
								});
							},
							.confirmText = confirmBtn,
							.confirmStyle = &st::attentionBoxButton,
						}));
					});
				},
				st::attentionBoxButton);
			box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		}));
}

} // namespace MakuGram
