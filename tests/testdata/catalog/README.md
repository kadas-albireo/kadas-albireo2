# Catalog provider test fixtures

Canned server replies used by `tests/src/gui/catalog/testkadascatalogproviders.cpp`.
The test serves them from a local HTTP server, `{{BASE}}` is replaced by its url
(i.e. `http://127.0.0.1:12345`) so that the urls in the replies point back to it.

Real replies can replace these files, as long as the urls pointing to other
catalog requests are rewritten to start with `{{BASE}}` and the expectations of
the tests are adapted.

- `common/wms_nested.xml`: WMS 1.3.0 capabilities, the layer `nested` has no CRS of its own and inherits the CRS of the root layer
- `common/wmts.xml`: WMTS capabilities with the layer `Tiles`
- `geoadmin/`: geo.admin catalog and `wms.geo.admin.ch` capabilities, the coordinate grid layer inherits its CRS like on the real service
- `portal/`: two pages of an ArcGIS portal search and the item details
- `vbs/`: VBS catalog listing
- `arcgisrest/`: ArcGIS REST services directory, `Svc` is also listed as feature service and `Tool` is a geoprocessing service, both must not be requested as map service
