#pragma once

#include <scwx/common/color_table.hpp>
#include <scwx/common/products.hpp>
#include <scwx/storm/custom_product.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QObject>
#include <QString>

namespace scwx::qt::grui
{

/**
 * Products the user wrote, from the .rsl.txt files in one folder. The first
 * start puts a few examples there. Reads the folder again when a file in it
 * changes.
 */
class CustomProducts : public QObject
{
   Q_OBJECT
   Q_DISABLE_COPY_MOVE(CustomProducts)

public:
   struct Entry
   {
      std::string file_ {}; // "CR.rsl.txt"
      std::string text_ {};

      // One of the two
      std::shared_ptr<const storm::CustomProduct> product_ {};
      std::string                                 error_ {};

      // Stays with the file, so that a panel keeps its product. Empty when all
      // of them are taken.
      std::optional<std::size_t> slot_ {};
   };

   explicit CustomProducts();
   ~CustomProducts() override;

   /** The rest can be called from any thread. By name of the file. */
   [[nodiscard]] std::vector<Entry> GetAll() const;
   /** Null when the slot has no product, or one with an error. */
   [[nodiscard]] std::shared_ptr<const storm::CustomProduct>
   Get(common::Level2Product product) const;

   /** The colors in the file, or those of the category it names. */
   [[nodiscard]] std::shared_ptr<common::ColorTable>
   GetColorTable(const storm::CustomProduct& product) const;

   static QString GetFolder();

   static std::shared_ptr<CustomProducts> Instance();

signals:
   void Changed();

private:
   class Impl;
   std::unique_ptr<Impl> p;
};

} // namespace scwx::qt::grui
