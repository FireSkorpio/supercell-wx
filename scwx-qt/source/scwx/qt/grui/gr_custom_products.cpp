#include <scwx/qt/grui/gr_custom_products.hpp>
#include <scwx/qt/grui/gr_settings.hpp>
#include <scwx/qt/main/application_paths.hpp>
#include <scwx/qt/settings/palette_settings.hpp>
#include <scwx/util/logger.hpp>

#include <algorithm>
#include <array>
#include <map>
#include <mutex>
#include <sstream>
#include <utility>

#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QStringList>
#include <QTimer>

namespace scwx::qt::grui
{

static const std::string logPrefix_ = "scwx::qt::grui::gr_custom_products";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

static constexpr qint64 kMostBytes_ = 1024 * 1024;

// Color tables of the categories that have another name in the settings
static const std::map<std::string, std::string> kPalettes_ {{"KDP", "PHI3"}};

class CustomProducts::Impl
{
public:
   explicit Impl(CustomProducts* self) : self_ {self} {}

   static void MakeFolder();
   void        Load();
   static void GiveSlots(std::vector<Entry>& entries);

   CustomProducts*    self_;
   QFileSystemWatcher watcher_ {};
   QTimer             timer_ {};

   mutable std::mutex mutex_ {};
   std::vector<Entry> entries_ {};
   // By path of the file
   mutable std::map<std::string, std::shared_ptr<common::ColorTable>>
      colorTables_ {};
};

CustomProducts::CustomProducts() : p(std::make_unique<Impl>(this))
{
   Impl::MakeFolder();
   p->Load();

   // Editors save in several steps
   static constexpr int kWaitMilliseconds_ = 300;
   p->timer_.setSingleShot(true);
   p->timer_.setInterval(kWaitMilliseconds_);
   connect(&p->timer_,
           &QTimer::timeout,
           this,
           [this]()
           {
              p->Load();
              Q_EMIT Changed();
           });
   connect(&p->watcher_,
           &QFileSystemWatcher::directoryChanged,
           &p->timer_,
           [this]() { p->timer_.start(); });
   connect(&p->watcher_,
           &QFileSystemWatcher::fileChanged,
           &p->timer_,
           [this]() { p->timer_.start(); });
}

CustomProducts::~CustomProducts() = default;

QString CustomProducts::GetFolder()
{
   return QString::fromStdString(
      (main::ApplicationPaths::GetLocation(
          main::ApplicationPaths::StandardLocation::Settings) /
       "custom-products")
         .string());
}

// Only when there is no folder yet. Examples that were deleted stay away.
void CustomProducts::Impl::MakeFolder()
{
   const QDir folder {GetFolder()};
   if (folder.exists() || !folder.mkpath("."))
   {
      return;
   }
   const QDir examples {QStringLiteral(":/res/fork/custom-products")};
   for (const QString& name : examples.entryList(QDir::Files))
   {
      const QString path = folder.filePath(name);
      if (QFile::copy(examples.filePath(name), path))
      {
         // Files inside of the app are read-only, and so are their copies
         QFile::setPermissions(path,
                               QFile::permissions(path) |
                                  QFileDevice::WriteOwner);
      }
   }
}

void CustomProducts::Impl::Load()
{
   const QDir         folder {GetFolder()};
   std::vector<Entry> entries {};
   QStringList        paths {};

   for (const QString& name : folder.entryList(
           {QStringLiteral("*.rsl.txt")}, QDir::Files, QDir::Name))
   {
      Entry entry {.file_ = name.toStdString()};
      paths.push_back(folder.filePath(name));

      QFile file {paths.back()};
      if (!file.open(QIODevice::ReadOnly))
      {
         entry.error_ = "The file can not be read";
      }
      else if (file.size() > kMostBytes_)
      {
         entry.error_ = "The file is too large";
      }
      else
      {
         entry.text_ = file.readAll().toStdString();

         // What did not change stays the same, and is not worked out again
         const auto same = std::ranges::find_if(
            entries_,
            [&](const Entry& old)
            { return old.file_ == entry.file_ && old.text_ == entry.text_; });
         if (same != entries_.cend() && same->product_ != nullptr)
         {
            entry.product_ = same->product_;
         }
         else
         {
            auto [product, error] = storm::CustomProduct::Parse(entry.text_);
            entry.product_        = std::move(product);
            entry.error_          = std::move(error);
         }
      }
      if (!entry.error_.empty())
      {
         logger_->warn("{}: {}", entry.file_, entry.error_);
      }
      entries.push_back(std::move(entry));
   }
   GiveSlots(entries);

   {
      const std::scoped_lock lock {mutex_};
      entries_ = std::move(entries);
   }

   // A file that an editor replaced is not watched any more
   if (folder.exists())
   {
      paths.push_back(folder.path());
   }
   for (const QString& path : watcher_.files() + watcher_.directories())
   {
      paths.removeAll(path);
   }
   if (!paths.empty())
   {
      watcher_.addPaths(paths);
   }
}

void CustomProducts::Impl::GiveSlots(std::vector<Entry>& entries)
{
   auto& setting = GrSettings::Instance().custom_products();

   // The slash can not be in the name of a file
   std::array<std::string, common::kCustomSlots_> files {};
   std::istringstream saved {setting.GetStagedOrValue()};
   for (std::string& slot : files)
   {
      std::getline(saved, slot, '/');
   }

   const auto isThere = [&](const std::string& file)
   {
      return std::ranges::any_of(
         entries, [&](const Entry& entry) { return entry.file_ == file; });
   };

   for (Entry& entry : entries)
   {
      auto slot = std::ranges::find(files, entry.file_);
      if (slot == files.end())
      {
         // A free one, or else that of a file that is gone
         slot = std::ranges::find(files, std::string {});
         if (slot == files.end())
         {
            slot = std::ranges::find_if_not(files, isThere);
         }
      }
      if (slot != files.end())
      {
         *slot       = entry.file_;
         entry.slot_ = static_cast<std::size_t>(slot - files.begin());
      }
   }

   std::string value {};
   for (const std::string& slot : files)
   {
      value += (&slot == files.data() ? "" : "/") + slot;
   }
   value.erase(value.find_last_not_of('/') + 1);
   if (value != setting.GetStagedOrValue())
   {
      setting.StageValue(value);
   }
}

std::vector<CustomProducts::Entry> CustomProducts::GetAll() const
{
   const std::scoped_lock lock {p->mutex_};
   return p->entries_;
}

std::shared_ptr<const storm::CustomProduct>
CustomProducts::Get(common::Level2Product product) const
{
   const auto             slot = common::GetCustomSlot(product);
   const std::scoped_lock lock {p->mutex_};
   for (const Entry& entry : p->entries_)
   {
      if (slot.has_value() && entry.slot_ == slot)
      {
         return entry.product_;
      }
   }
   return nullptr;
}

std::shared_ptr<common::ColorTable>
CustomProducts::GetColorTable(const storm::CustomProduct& product) const
{
   const storm::CustomCategory& category = product.category();
   if (category.colorTable_ != nullptr)
   {
      return category.colorTable_;
   }

   const auto  palette = kPalettes_.find(category.name_);
   const auto& setting = settings::PaletteSettings::Instance().palette(
      palette != kPalettes_.cend() ? palette->second : category.name_);

   const std::scoped_lock lock {p->mutex_};
   for (const std::string& path : {setting.GetValue(), setting.GetDefault()})
   {
      auto& table = p->colorTables_[path];
      if (table == nullptr)
      {
         QFile file {QString::fromStdString(path)};
         if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
         {
            continue;
         }
         std::istringstream text {file.readAll().toStdString()};
         table = common::ColorTable::Load(text);
      }
      if (table->IsValid())
      {
         return table;
      }
   }
   return nullptr;
}

std::shared_ptr<CustomProducts> CustomProducts::Instance()
{
   static std::weak_ptr<CustomProducts> reference {};
   static std::mutex                    mutex {};

   const std::scoped_lock lock {mutex};
   auto                   instance = reference.lock();
   if (instance == nullptr)
   {
      instance  = std::make_shared<CustomProducts>();
      reference = instance;
   }
   return instance;
}

} // namespace scwx::qt::grui
