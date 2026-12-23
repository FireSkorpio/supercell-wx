#include <scwx/qt/grui/gr_outlook_map.hpp>
#include <scwx/qt/grui/gr_theme.hpp>
#include <scwx/qt/map/map_context.hpp>
#include <scwx/qt/map/map_provider.hpp>
#include <scwx/qt/settings/general_settings.hpp>
#include <scwx/qt/settings/map_settings.hpp>
#include <scwx/qt/util/maplibre.hpp>
#include <scwx/util/logger.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMapLibre/Map>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QWheelEvent>

namespace scwx::qt::grui
{

static const std::string logPrefix_ = "scwx::qt::grui::gr_outlook_map";
static const auto        logger_    = scwx::util::Logger::Create(logPrefix_);

static const QString kOutlookSource_ {QStringLiteral("scwx.fork.outlook")};
static const QString kSymbolPrefix_ {QStringLiteral("scwx.fork.symbol.")};
static const QString kBulletinSource_ {QStringLiteral("scwx.fork.bulletins")};

static constexpr int kHatches_ = 3;

static const common::Coordinate kSouthWest_ {23.5, -126.0};
static const common::Coordinate kNorthEast_ {50.5, -65.5};

const char* GetBulletinColor(outlook::BulletinType type)
{
   switch (type)
   {
   case outlook::BulletinType::TornadoWatch: return "#ff3b3b";
   case outlook::BulletinType::SevereWatch: return "#4da3ff";
   default: return "#c77dff";
   }
}

QImage MakeSymbol(const outlook::Area& area)
{
   static constexpr int kSize_     = 24;
   static constexpr int kTextSize_ = 14;

   QImage image {kSize_, kSize_, QImage::Format_ARGB32_Premultiplied};
   image.fill(Qt::transparent);

   QPainter painter {&image};
   painter.setRenderHint(QPainter::Antialiasing);
   painter.setPen(QPen {QColor {QStringLiteral("#101010")}, 2.0});
   painter.setBrush(QColor {QString::fromStdString(area.fill_)});
   painter.drawEllipse(image.rect().adjusted(2, 2, -2, -2));
   QFont font = painter.font();
   font.setPixelSize(kTextSize_);
   font.setBold(true);
   painter.setFont(font);
   painter.drawText(
      image.rect(), Qt::AlignCenter, QString::fromStdString(area.symbol_));
   return image;
}

QImage MakeHatch(int hatch)
{
   static constexpr int                       kSize_  = 24;
   static constexpr std::array<int, kHatches_> kSteps_ {24, 12, 8};

   QImage image {kSize_, kSize_, QImage::Format_ARGB32_Premultiplied};
   image.fill(Qt::transparent);

   QPainter painter {&image};
   painter.setRenderHint(QPainter::Antialiasing);
   painter.setPen(QPen {QColor {0, 0, 0, 200}, 1.8});
   for (int x = -kSize_; x <= 2 * kSize_;
        x += kSteps_.at(static_cast<std::size_t>(hatch - 1)))
   {
      painter.drawLine(x, kSize_, x + kSize_, 0);
   }
   return image;
}

static QJsonArray ToJson(const std::vector<common::Coordinate>& ring)
{
   QJsonArray list {};
   for (const auto& place : ring)
   {
      list.append(QJsonArray {place.longitude_, place.latitude_});
   }
   return list;
}

static QJsonObject ToJson(const outlook::Shape& shape, QJsonObject properties)
{
   QJsonObject geometry {};
   switch (shape.type_)
   {
   case outlook::ShapeType::Polygon:
   {
      QJsonArray rings {};
      for (const auto& ring : shape.rings_)
      {
         rings.append(ToJson(ring));
      }
      geometry.insert("type", "Polygon");
      geometry.insert("coordinates", rings);
      break;
   }
   case outlook::ShapeType::Line:
      geometry.insert("type", "LineString");
      geometry.insert("coordinates", ToJson(shape.rings_.front()));
      break;
   case outlook::ShapeType::Point:
      geometry.insert("type", "Point");
      geometry.insert("coordinates", ToJson(shape.rings_.front()).first());
      break;
   }
   return {{"type", "Feature"},
           {"geometry", geometry},
           {"properties", std::move(properties)}};
}

static QByteArray ToDocument(const QJsonArray& features)
{
   return QJsonDocument {
      QJsonObject {{"type", "FeatureCollection"}, {"features", features}}}
      .toJson(QJsonDocument::Compact);
}

class OutlookMap::Impl
{
public:
   explicit Impl(OutlookMap* self) : self_ {self}
   {
      connection_ = settings::GeneralSettings::Instance()
                       .map_provider()
                       .changed_signal()
                       .connect([this](const auto&) { providerChanged_ = true; });
   }

   void MakeMap();
   void AddLayers();
   void AdaptStyle();
   void UpdateAttribution(const QString& html);
   void UpdateSource(const QString& id, const QByteArray& data);
   void Fit();

   OutlookMap* self_;

   std::shared_ptr<map::MapContext> context_ {
      std::make_shared<map::MapContext>()};
   std::shared_ptr<QMapLibre::Map> map_ {};
   std::vector<std::string>        drawBelow_ {};
   boost::signals2::scoped_connection connection_ {};
   bool                               providerChanged_ {false};
   bool                               styleReady_ {false};
   bool                               fitted_ {false};

   QLabel* attribution_ {nullptr};

   common::Coordinate southWest_ {kSouthWest_};
   common::Coordinate northEast_ {kNorthEast_};

   std::map<QString, QImage> symbols_ {};

   QByteArray outlookData_ {ToDocument({})};
   QByteArray bulletinData_ {ToDocument({})};

   QPointF lastPosition_ {};
   QPointF pressPosition_ {};

   CursorHandler hoverHandler_ {};
   CursorHandler clickHandler_ {};
};

OutlookMap::OutlookMap(QWidget* parent) :
    QOpenGLWidget(parent), p(std::make_unique<Impl>(this))
{
   if (settings::GeneralSettings::Instance().anti_aliasing_enabled().GetValue())
   {
      static constexpr int kSamples_ = 4;
      QSurfaceFormat       format    = QSurfaceFormat::defaultFormat();
      format.setSamples(kSamples_);
      setFormat(format);
   }
   setMouseTracking(true);

   p->attribution_ = new QLabel(this); // NOLINT: Qt owns it
   p->attribution_->setOpenExternalLinks(true);
   p->attribution_->setStyleSheet(
      QStringLiteral("background: rgba(0, 0, 0, 0.6); color: %1; "
                     "font-size: 11px; padding: 1px 4px;")
         .arg(color::kMuted));
   p->attribution_->hide();
}

OutlookMap::~OutlookMap()
{
   // The map frees its textures
   makeCurrent();
   p->context_->set_map(nullptr);
   p->map_.reset();
   doneCurrent();
}

void OutlookMap::initializeGL()
{
   p->MakeMap();
}

void OutlookMap::Impl::MakeMap()
{
   const auto provider = map::GetMapProvider(
      settings::GeneralSettings::Instance().map_provider().GetValue());
   const auto& info = map::GetMapProviderInfo(provider);

   QMapLibre::Settings settings {};
   map::ConfigureMapSettings(provider, settings);

   styleReady_      = false;
   providerChanged_ = false;
   map_             = std::make_shared<QMapLibre::Map>(
      nullptr, settings, self_->size(), self_->devicePixelRatioF());
   context_->set_map_provider(provider);
   context_->set_map(map_);

   connect(map_.get(),
           &QMapLibre::Map::needsRendering,
           self_,
           [this]() { self_->update(); });
   connect(map_.get(),
           &QMapLibre::Map::mapChanged,
           self_,
           [this](QMapLibre::Map::MapChange change)
           {
              if (change == QMapLibre::Map::MapChangeDidFinishLoadingStyle)
              {
                 AddLayers();
              }
           });
   connect(map_.get(),
           &QMapLibre::Map::mapLoadingFailed,
           self_,
           [this](QMapLibre::Map::MapLoadingFailure, const QString& reason)
           {
              logger_->error("Map loading failed: {}", reason.toStdString());
              if (!styleReady_)
              {
                 // The areas are still of use on an empty map
                 util::maplibre::SetMapStyleUrl(context_, {});
              }
           });

   connect(map_.get(),
           &QMapLibre::Map::copyrightsChanged,
           self_,
           [this](const QString& html) { UpdateAttribution(html); });

   // The style of the first radar map, when it is one of the provider's
   const auto& styles = info.mapStyles_;
   if (styles.empty())
   {
      util::maplibre::SetMapStyleUrl(context_, {});
      return;
   }
   auto it = std::ranges::find(
      styles,
      settings::MapSettings::Instance().map_style(0).GetValue(),
      &map::MapStyle::name_);
   if (it == styles.cend())
   {
      it = styles.cbegin();
   }
   drawBelow_ = it->drawBelow_;
   util::maplibre::SetMapStyleUrl(context_, it->url_);
}

void OutlookMap::Impl::UpdateAttribution(const QString& html)
{
   attribution_->setText(html);
   attribution_->setVisible(!html.isEmpty() &&
                            settings::GeneralSettings::Instance()
                               .show_map_attribution()
                               .GetValue());
   attribution_->adjustSize();
   attribution_->move(self_->width() - attribution_->width(),
                      self_->height() - attribution_->height());
}

/**
 * The styles are made for a dark radar map. Under bright areas, roads would
 * cover everything, and gray names could not be read. The names of the layers
 * differ between providers, so go by the words in them.
 */
void OutlookMap::Impl::AdaptStyle()
{
   static const QRegularExpression kClutter_ {
      QStringLiteral("road|highway|motorway|street|rail|transit|path|tunnel|"
                     "bridge|aeroway|runway|taxiway|pier|building|ferry"),
      QRegularExpression::CaseInsensitiveOption};
   static const QRegularExpression kBorder_ {
      QStringLiteral("border|boundary|admin"),
      QRegularExpression::CaseInsensitiveOption};
   static const QRegularExpression kName_ {
      QStringLiteral("label|place|name|city|town|village|state|country|capital"),
      QRegularExpression::CaseInsensitiveOption};

   for (const QString& id : map_->layerIds())
   {
      if (id.contains(kClutter_))
      {
         map_->setLayoutProperty(id, "visibility", "none");
      }
      else if (id.contains(kBorder_))
      {
         map_->setPaintProperty(id, "line-color", "#7d8794");
      }
      else if (id.contains(kName_))
      {
         map_->setPaintProperty(id, "text-color", "#ffffff");
         map_->setPaintProperty(id, "text-halo-color", "#000000");
         map_->setPaintProperty(id, "text-halo-width", 1.4);
         map_->setPaintProperty(id, "text-halo-blur", 0.0);
      }
   }
}

void OutlookMap::Impl::AddLayers()
{
   AdaptStyle();

   const auto get = [](const char* name)
   { return QVariant {QVariantList {"get", name}}; };
   const auto only = [](const char* name, const QVariant& value)
   {
      return QVariant {
         QVariantList {"==", QVariantList {"get", name}, value}};
   };

   const QString before =
      QString::fromStdString(util::maplibre::FindMapSymbologyLayer(
         map_->layerIds(), drawBelow_));

   map_->addSource(kOutlookSource_,
                   {{"type", "geojson"}, {"data", outlookData_}});
   map_->addSource(kBulletinSource_,
                   {{"type", "geojson"}, {"data", bulletinData_}});

   const QString fill = kOutlookSource_ + ".fill";
   map_->addLayer(
      fill, {{"type", "fill"}, {"source", kOutlookSource_}}, before);
   map_->setFilter(fill, only("filled", true));
   map_->setLayoutProperty(fill, "fill-sort-key", get("order"));
   map_->setPaintProperty(fill, "fill-color", get("fill"));
   map_->setPaintProperty(fill, "fill-opacity", get("opacity"));

   for (int hatch = 1; hatch <= kHatches_; ++hatch)
   {
      const QString id = kOutlookSource_ + QStringLiteral(".hatch%1").arg(hatch);
      map_->addImage(id, MakeHatch(hatch));
      map_->addLayer(
         id, {{"type", "fill"}, {"source", kOutlookSource_}}, before);
      map_->setFilter(id, only("hatch", hatch));
      map_->setPaintProperty(id, "fill-pattern", id);
   }

   const QString line = kOutlookSource_ + ".line";
   map_->addLayer(
      line, {{"type", "line"}, {"source", kOutlookSource_}}, before);
   map_->setLayoutProperty(line, "line-sort-key", get("order"));
   map_->setLayoutProperty(line, "line-join", "round");
   map_->setPaintProperty(line, "line-color", get("line"));
   map_->setPaintProperty(line, "line-width", get("width"));

   // On top of everything, with a dark edge to stand out on any color
   for (const auto& [name, width] : {std::pair {".edge", 6.0}, {".line", 3.0}})
   {
      const QString id = kBulletinSource_ + name;
      map_->addLayer(id, {{"type", "line"}, {"source", kBulletinSource_}});
      map_->setLayoutProperty(id, "line-join", "round");
      map_->setPaintProperty(id, "line-width", width);
      map_->setPaintProperty(id,
                             "line-color",
                             width > 3.0 ? QVariant {"rgba(0, 0, 0, 0.75)"} :
                                           get("line"));
   }

   for (const auto& [id, image] : symbols_)
   {
      map_->addImage(id, image);
   }
   const QString symbol = kOutlookSource_ + ".symbol";
   map_->addLayer(symbol, {{"type", "symbol"}, {"source", kOutlookSource_}});
   map_->setFilter(symbol, QVariantList {"has", "symbol"});
   map_->setLayoutProperty(symbol, "icon-image", get("symbol"));
   map_->setLayoutProperty(symbol, "icon-allow-overlap", true);
   map_->setLayoutProperty(symbol, "icon-ignore-placement", true);
   map_->setLayoutProperty(symbol, "symbol-sort-key", get("order"));

   styleReady_ = true;
}

void OutlookMap::Impl::UpdateSource(const QString& id, const QByteArray& data)
{
   // Before that, AddLayers() uses what is saved
   if (styleReady_)
   {
      map_->updateSource(id, {{"type", "geojson"}, {"data", data}});
      self_->update();
   }
}

void OutlookMap::Impl::Fit()
{
   const auto [center, zoom] = map_->coordinateZoomForBounds(
      {southWest_.latitude_, southWest_.longitude_},
      {northEast_.latitude_, northEast_.longitude_});
   map_->setCoordinateZoom(center, zoom);
}

void OutlookMap::resizeEvent(QResizeEvent* event)
{
   QOpenGLWidget::resizeEvent(event);
   p->attribution_->move(width() - p->attribution_->width(),
                         height() - p->attribution_->height());
}

void OutlookMap::paintGL()
{
   if (p->providerChanged_)
   {
      p->context_->set_map(nullptr);
      p->map_.reset();
      p->fitted_ = false;
      p->MakeMap();
   }

   p->map_->resize(size());
   if (!p->fitted_)
   {
      p->fitted_ = true;
      p->Fit();
   }
   p->map_->setOpenGLFramebufferObject(defaultFramebufferObject(),
                                       size() * devicePixelRatioF());
   p->map_->render();
}

void OutlookMap::SetOutlook(
   const std::shared_ptr<const outlook::Outlook>& outlook)
{
   QJsonArray features {};
   if (outlook != nullptr)
   {
      for (const outlook::Area& area : outlook->areas_)
      {
         QJsonObject properties {
            {"fill", QString::fromStdString(area.fill_)},
            {"line", QString::fromStdString(area.line_)},
            {"filled", !area.fill_.empty() && area.symbol_.empty()},
            {"opacity", area.opacity_},
            {"width", area.width_},
            {"hatch", area.hatch_},
            {"order", area.order_}};
         if (!area.symbol_.empty())
         {
            const QString id = kSymbolPrefix_ +
                               QString::fromStdString(area.symbol_ + area.fill_);
            if (!p->symbols_.contains(id))
            {
               const QImage image = MakeSymbol(area);
               p->symbols_.emplace(id, image);
               if (p->styleReady_)
               {
                  p->map_->addImage(id, image);
               }
            }
            properties.insert("symbol", id);
         }
         for (const outlook::Shape& shape : area.shapes_)
         {
            features.append(ToJson(shape, properties));
         }
      }
   }
   p->outlookData_ = ToDocument(features);
   p->UpdateSource(kOutlookSource_, p->outlookData_);
}

void OutlookMap::SetBulletins(const Bulletins& bulletins)
{
   QJsonArray features {};
   for (const auto& bulletin : bulletins)
   {
      const QJsonObject properties {
         {"line", GetBulletinColor(bulletin->type_)}};
      for (const outlook::Shape& shape : bulletin->shapes_)
      {
         features.append(ToJson(shape, properties));
      }
   }
   p->bulletinData_ = ToDocument(features);
   p->UpdateSource(kBulletinSource_, p->bulletinData_);
}

void OutlookMap::SetHome(const common::Coordinate& southWest,
                         const common::Coordinate& northEast)
{
   p->southWest_ = southWest;
   p->northEast_ = northEast;
}

void OutlookMap::SetDefaultHome()
{
   SetHome(kSouthWest_, kNorthEast_);
}

double OutlookMap::GetDistance(const common::Coordinate& one,
                               const common::Coordinate& other) const
{
   if (p->map_ == nullptr)
   {
      return HUGE_VAL;
   }
   const QPointF difference =
      p->map_->pixelForCoordinate({one.latitude_, one.longitude_}) -
      p->map_->pixelForCoordinate({other.latitude_, other.longitude_});
   return std::hypot(difference.x(), difference.y());
}

void OutlookMap::ResetView()
{
   p->fitted_ = false;
   update();
}

void OutlookMap::Zoom(double delta)
{
   if (p->map_ != nullptr)
   {
      p->map_->scaleBy(std::exp2(delta), QRectF {rect()}.center());
   }
}

void OutlookMap::SetHoverHandler(CursorHandler handler)
{
   p->hoverHandler_ = std::move(handler);
}

void OutlookMap::SetClickHandler(CursorHandler handler)
{
   p->clickHandler_ = std::move(handler);
}

void OutlookMap::mousePressEvent(QMouseEvent* event)
{
   p->lastPosition_  = event->position();
   p->pressPosition_ = event->position();
   event->accept();
}

void OutlookMap::mouseMoveEvent(QMouseEvent* event)
{
   if (p->map_ == nullptr)
   {
      return;
   }
   if ((event->buttons() & (Qt::LeftButton | Qt::MiddleButton)) != 0)
   {
      p->map_->moveBy(event->position() - p->lastPosition_);
   }
   else if (p->hoverHandler_ != nullptr)
   {
      const auto [latitude, longitude] =
         p->map_->coordinateForPixel(event->position());
      p->hoverHandler_({latitude, longitude},
                       event->globalPosition().toPoint());
   }
   p->lastPosition_ = event->position();
   event->accept();
}

void OutlookMap::mouseReleaseEvent(QMouseEvent* event)
{
   static constexpr double kStill_ = 4.0;
   const QPointF           moved   = event->position() - p->pressPosition_;
   if (p->map_ != nullptr && event->button() == Qt::LeftButton &&
       std::hypot(moved.x(), moved.y()) < kStill_ &&
       p->clickHandler_ != nullptr)
   {
      const auto [latitude, longitude] =
         p->map_->coordinateForPixel(event->position());
      p->clickHandler_({latitude, longitude},
                       event->globalPosition().toPoint());
   }
   event->accept();
}

void OutlookMap::wheelEvent(QWheelEvent* event)
{
   if (p->map_ == nullptr || event->angleDelta().y() == 0)
   {
      return;
   }
   // Same speed as the radar maps
   static constexpr double kWheel_ = 1200.0;
   double factor = static_cast<double>(event->angleDelta().y()) / kWheel_;
   if (factor <= -1.0)
   {
      factor = 1.0 / factor;
   }
   p->map_->scaleBy(1.0 + factor, event->position());
   event->accept();
}

} // namespace scwx::qt::grui
