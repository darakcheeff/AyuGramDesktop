#include "ayu/features/pending_folders/pending_folders.h"

#include "apiwrap.h"
#include "base/call_delayed.h"
#include "base/unixtime.h"
#include "boxes/choose_filter_box.h"
#include "core/application.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_chat_filters.h"
#include "data/data_folder.h"
#include "data/data_session.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_row.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace Ayu::PendingFolders {
namespace {

constexpr auto kEntryTtlSeconds = int64(30) * 24 * 3600;
constexpr auto kStartupCheckDelay = 4 * crl::time(1000);
constexpr auto kJoinPromptDuration = 8 * crl::time(1000);

struct PendingEntry {
	uint64 accountId = 0;
	uint64 peerId = 0;
	QString inviteHash;
	QString title;
	std::vector<FilterId> filterIds;
	int64 createdAt = 0;
};

[[nodiscard]] QString StoragePath() {
	return cWorkingDir() + u"tdata/ayu_pending_folders.json"_q;
}

[[nodiscard]] std::vector<PendingEntry> &Entries() {
	static auto loaded = false;
	static auto list = std::vector<PendingEntry>();
	if (!loaded) {
		loaded = true;
		auto file = QFile(StoragePath());
		if (file.open(QIODevice::ReadOnly)) {
			const auto doc = QJsonDocument::fromJson(file.readAll());
			const auto now = int64(base::unixtime::now());
			if (doc.isArray()) {
				for (const auto &val : doc.array()) {
					if (!val.isObject()) {
						continue;
					}
					const auto obj = val.toObject();
					auto entry = PendingEntry{
						.accountId = obj.value(u"accountId"_q).toString().toULongLong(),
						.peerId = obj.value(u"peerId"_q).toString().toULongLong(),
						.inviteHash = obj.value(u"inviteHash"_q).toString(),
						.title = obj.value(u"title"_q).toString().trimmed(),
						.createdAt = obj.value(u"createdAt"_q).toVariant().toLongLong(),
					};
					const auto filtersArr = obj.value(u"filterIds"_q).toArray();
					for (const auto &f : filtersArr) {
						const auto id = FilterId(f.toInt());
						if (id != 0) {
							entry.filterIds.push_back(id);
						}
					}
					if (!entry.accountId
						|| entry.filterIds.empty()
						|| (entry.createdAt > 0
							&& (now - entry.createdAt) > kEntryTtlSeconds)) {
						continue;
					}
					list.push_back(std::move(entry));
				}
			}
		}
	}
	return list;
}

void SaveEntries() {
	const auto now = int64(base::unixtime::now());
	auto &list = Entries();
	list.erase(
		ranges::remove_if(list, [&](const PendingEntry &e) {
			return !e.accountId
				|| e.filterIds.empty()
				|| (e.createdAt > 0 && (now - e.createdAt) > kEntryTtlSeconds);
		}),
		end(list));

	auto arr = QJsonArray();
	for (const auto &entry : list) {
		auto filtersArr = QJsonArray();
		for (const auto id : entry.filterIds) {
			filtersArr.append(int(id));
		}
		auto obj = QJsonObject();
		obj.insert(u"accountId"_q, QString::number(entry.accountId));
		obj.insert(u"peerId"_q, QString::number(entry.peerId));
		obj.insert(u"inviteHash"_q, entry.inviteHash);
		obj.insert(u"title"_q, entry.title);
		obj.insert(u"filterIds"_q, filtersArr);
		obj.insert(u"createdAt"_q, qint64(entry.createdAt));
		arr.append(obj);
	}
	QDir().mkpath(QFileInfo(StoragePath()).absolutePath());
	auto file = QFile(StoragePath());
	if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		file.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
	}
}

void UpsertEntry(
		uint64 accountId,
		PeerId peerId,
		const QString &inviteHash,
		const QString &title,
		std::vector<FilterId> filterIds) {
	auto &list = Entries();
	const auto trimmedTitle = title.trimmed();
	const auto rawPeerId = peerId.value;
	const auto it = ranges::find_if(list, [&](const PendingEntry &e) {
		if (e.accountId != accountId) {
			return false;
		}
		if (rawPeerId && e.peerId == rawPeerId) {
			return true;
		}
		if (!inviteHash.isEmpty() && e.inviteHash == inviteHash) {
			return true;
		}
		return !trimmedTitle.isEmpty()
			&& e.title.compare(trimmedTitle, Qt::CaseInsensitive) == 0;
	});
	if (filterIds.empty()) {
		if (it != end(list)) {
			list.erase(it);
			SaveEntries();
		}
		return;
	}
	if (it != end(list)) {
		if (rawPeerId) {
			it->peerId = rawPeerId;
		}
		if (!inviteHash.isEmpty()) {
			it->inviteHash = inviteHash;
		}
		if (!trimmedTitle.isEmpty()) {
			it->title = trimmedTitle;
		}
		it->filterIds = std::move(filterIds);
		it->createdAt = int64(base::unixtime::now());
	} else {
		list.push_back(PendingEntry{
			.accountId = accountId,
			.peerId = rawPeerId,
			.inviteHash = inviteHash,
			.title = trimmedTitle,
			.filterIds = std::move(filterIds),
			.createdAt = int64(base::unixtime::now()),
		});
	}
	SaveEntries();
}

void ShowAssignedToast(
		not_null<Main::Session*> session,
		const QString &peerName,
		const QStringList &folderNames) {
	if (folderNames.isEmpty()) {
		return;
	}
	const auto window = Core::App().activeWindow();
	if (!window) {
		return;
	}
	const auto controller = window->sessionController();
	if (!controller || &controller->session() != session) {
		return;
	}
	const auto text = QString::fromUtf8("«%1» одобрен и добавлен в папку: %2")
		.arg(peerName, folderNames.join(u", "_q));
	controller->showToast(text);
}

bool ApplyEntryToPeer(
		not_null<Main::Session*> session,
		not_null<PeerData*> peer,
		const PendingEntry &entry) {
	const auto history = session->data().history(peer);
	const auto validator = ChooseFilterValidator(history);
	const auto &filters = session->data().chatsFilters().list();
	auto addedNames = QStringList();
	for (const auto filterId : entry.filterIds) {
		const auto it = ranges::find(
			filters,
			filterId,
			&Data::ChatFilter::id);
		if (it == end(filters)) {
			continue;
		}
		if (!it->contains(history) && validator.canAdd(filterId)) {
			const auto limit = validator.limitReached(filterId, true);
			if (!limit.reached) {
				validator.add(filterId);
				addedNames.push_back(it->title().text.text);
			}
		}
	}
	if (!addedNames.isEmpty()) {
		ShowAssignedToast(session, peer->name(), addedNames);
	}
	return true;
}

void CheckPeerMatch(
		not_null<Main::Session*> session,
		not_null<ChannelData*> channel) {
	if (!channel->amIn()) {
		return;
	}
	const auto accountId = session->userId().bare;
	const auto rawPeerId = channel->id.value;
	const auto name = channel->name().trimmed();
	auto &list = Entries();
	auto matched = std::vector<PendingEntry>();
	for (auto i = list.begin(); i != list.end();) {
		if (i->accountId != accountId) {
			++i;
			continue;
		}
		const auto byPeer = (i->peerId != 0 && i->peerId == rawPeerId);
		const auto byTitle = (i->peerId == 0
			&& !i->title.isEmpty()
			&& !name.isEmpty()
			&& i->title.compare(name, Qt::CaseInsensitive) == 0);
		if (byPeer || byTitle) {
			matched.push_back(std::move(*i));
			i = list.erase(i);
		} else {
			++i;
		}
	}
	if (matched.empty()) {
		return;
	}
	SaveEntries();
	for (const auto &entry : matched) {
		ApplyEntryToPeer(session, channel, entry);
	}
}

void CheckExistingAndInvites(not_null<Main::Session*> session) {
	const auto accountId = session->userId().bare;
	const auto hasForAccount = ranges::any_of(Entries(), [&](const PendingEntry &e) {
		return e.accountId == accountId;
	});
	if (!hasForAccount) {
		return;
	}

	const auto scanList = [&](not_null<Dialogs::IndexedList*> dialogs) {
		for (const auto &row : dialogs->all()) {
			if (const auto history = row->history()) {
				if (const auto channel = history->peer->asChannel()) {
					if (channel->amIn()) {
						CheckPeerMatch(session, channel);
					}
				}
			}
		}
	};
	scanList(session->data().chatsList()->indexed());
	if (const auto archive = session->data().folderLoaded(Data::Folder::kId)) {
		scanList(archive->chatsList()->indexed());
	}

	auto hashesToCheck = std::vector<QString>();
	for (const auto &entry : Entries()) {
		if (entry.accountId == accountId && !entry.inviteHash.isEmpty()) {
			hashesToCheck.push_back(entry.inviteHash);
		}
	}
	for (const auto &hash : hashesToCheck) {
		session->api().request(MTPmessages_CheckChatInvite(
			MTP_string(hash)
		)).done([=](const MTPChatInvite &result) {
			result.match([&](const MTPDchatInviteAlready &data) {
				if (const auto peer = session->data().processChat(data.vchat())) {
					auto &list = Entries();
					auto matched = std::vector<PendingEntry>();
					for (auto i = list.begin(); i != list.end();) {
						if (i->accountId == accountId
							&& i->inviteHash == hash) {
							matched.push_back(std::move(*i));
							i = list.erase(i);
						} else {
							++i;
						}
					}
					if (!matched.empty()) {
						SaveEntries();
						for (const auto &entry : matched) {
							ApplyEntryToPeer(session, peer, entry);
						}
					}
				}
			}, [](const auto &) {
			});
		}).fail([](const MTP::Error &) {
		}).send();
	}
}

void ShowPickFoldersBox(
		not_null<Main::Session*> session,
		std::shared_ptr<Ui::Show> show,
		PeerId peerId,
		const QString &inviteHash,
		const QString &title) {
	if (!show) {
		return;
	}
	show->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(QString::fromUtf8("Добавить в папку после одобрения")));
		if (!title.isEmpty()) {
			box->addRow(
				object_ptr<Ui::FlatLabel>(
					box,
					QString::fromUtf8("Когда администратор одобрит заявку в «%1», чат автоматически попадёт в выбранные папки:").arg(title),
					st::boxLabel),
				st::boxRowPadding);
		}

		struct Row {
			FilterId id = 0;
			QPointer<Ui::Checkbox> checkbox;
		};
		const auto rows = box->lifetime().make_state<std::vector<Row>>();
		const auto &filters = session->data().chatsFilters().list();
		for (const auto &filter : filters) {
			const auto id = filter.id();
			if (!id) {
				continue;
			}
			const auto cb = box->addRow(
				object_ptr<Ui::Checkbox>(
					box,
					filter.title().text.text,
					false,
					st::defaultBoxCheckbox),
				st::boxRowPadding);
			rows->push_back({ id, cb });
		}

		box->addButton(tr::lng_settings_save(), [=] {
			auto selected = std::vector<FilterId>();
			for (const auto &row : *rows) {
				if (row.checkbox && row.checkbox->checked()) {
					selected.push_back(row.id);
				}
			}
			if (!selected.empty()) {
				UpsertEntry(
					session->userId().bare,
					peerId,
					inviteHash,
					title,
					std::move(selected));
				show->showToast(QString::fromUtf8(
					"Выбор сохранён: после одобрения чат будет добавлен в выбранные папки"));
			}
			box->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] {
			box->closeBox();
		});
	}));
}

} // namespace

void TrackSession(not_null<Main::Session*> session) {
	session->changes().peerUpdates(
		Data::PeerUpdate::Flag::ChannelAmIn
	) | rpl::on_next([=](const Data::PeerUpdate &update) {
		if (const auto channel = update.peer->asChannel()) {
			if (channel->amIn()) {
				CheckPeerMatch(session, channel);
			}
		}
	}, session->lifetime());

	base::call_delayed(kStartupCheckDelay, session, [=] {
		CheckExistingAndInvites(session);
	});
}

void PromptOnJoinRequest(
		not_null<Main::Session*> session,
		std::shared_ptr<Ui::Show> show,
		PeerId peerId,
		const QString &inviteHash,
		const QString &title,
		bool isGroup) {
	if (!show) {
		return;
	}
	const auto baseText = isGroup
		? tr::lng_group_request_sent(tr::now)
		: tr::lng_group_request_sent_channel(tr::now);

	const auto &filters = session->data().chatsFilters().list();
	const auto hasCustomFilters = ranges::any_of(filters, [](const Data::ChatFilter &f) {
		return f.id() != 0;
	});
	if (!hasCustomFilters) {
		show->showToast(baseText, kJoinPromptDuration);
		return;
	}

	auto text = TextWithEntities{ baseText + u"\n"_q };
	text.append(tr::link(
		QString::fromUtf8("Выбрать папку после одобрения →"),
		u"internal:ayu_pending_folder"_q));

	const auto weakSession = base::make_weak(session);
	show->showToast({
		.text = std::move(text),
		.filter = [=](const ClickHandlerPtr &, Qt::MouseButton) {
			if (const auto strong = weakSession.get()) {
				ShowPickFoldersBox(strong, show, peerId, inviteHash, title);
			}
			return false;
		},
		.duration = kJoinPromptDuration,
	});
}

} // namespace Ayu::PendingFolders
