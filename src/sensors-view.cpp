#include <config.h>

#include <gtk/gtk.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "sensors-view.h"
#include "application.h"
#include "graph-behaviors.h"
#include "load-graph.h"
#include "util.h"

namespace {
namespace fs = std::filesystem;

std::string
read_trim (const std::string &path)
{
  std::ifstream f (path);
  std::string s;
  if (f) std::getline (f, s);
  return s;
}

// Does /sys file yield a parseable number on read? (some amdgpu entries
// exist but return empty / error when the device is inaccessible)
bool
path_readable_number (const std::string &path)
{
  FILE *f = fopen (path.c_str (), "r");
  if (!f) return false;
  double v;
  bool ok = fscanf (f, "%lf", &v) == 1;
  fclose (f);
  return ok;
}

std::vector<fs::path>
find_chips (const std::string &chip_name)
{
  std::vector<fs::path> out;
  const fs::path hwmon_root = "/sys/class/hwmon";
  if (!fs::exists (hwmon_root)) return out;
  for (auto &e : fs::directory_iterator (hwmon_root)) {
    if (read_trim ((e.path () / "name").string ()) == chip_name)
      out.push_back (e.path ());
  }
  std::sort (out.begin (), out.end ());
  return out;
}

std::string
find_cpu_temp_path ()
{
  for (const char *name : {"k10temp", "coretemp", "zenpower"}) {
    for (auto &d : find_chips (name)) {
      std::string p = (d / "temp1_input").string ();
      if (path_readable_number (p)) return p;
    }
  }
  return "";
}

std::string
find_gpu_temp_path ()
{
  for (auto &d : find_chips ("amdgpu")) {
    std::string p = (d / "temp1_input").string ();
    if (path_readable_number (p)) return p;
  }
  return "";
}

std::vector<std::string>
find_ram_temp_paths ()
{
  std::vector<std::string> out;
  for (auto &d : find_chips ("spd5118")) {
    std::string p = (d / "temp1_input").string ();
    if (path_readable_number (p)) out.push_back (p);
  }
  return out;
}

std::vector<std::string>
find_fan_paths ()
{
  std::vector<std::string> out;
  for (auto &d : find_chips ("cros_ec")) {
    for (int i = 1; i <= 8; ++i) {
      std::string p = (d / ("fan" + std::to_string (i) + "_input")).string ();
      if (path_readable_number (p)) out.push_back (p);
    }
  }
  return out;
}

// Build one labeled graph section and append to container.
void
add_graph_section (GtkBox *container,
                   const char *title,
                   LoadGraph *graph,
                   const std::vector<std::pair<std::string, GtkLabel*>> &rows)
{
  GtkWidget *expander = gtk_expander_new (NULL);
  gtk_expander_set_expanded (GTK_EXPANDER (expander), TRUE);
  gtk_widget_set_vexpand (expander, TRUE);

  GtkWidget *header = gtk_label_new (NULL);
  gchar *markup = g_markup_printf_escaped ("<b>%s</b>", title);
  gtk_label_set_markup (GTK_LABEL (header), markup);
  g_free (markup);
  gtk_widget_set_halign (header, GTK_ALIGN_START);
  gtk_widget_set_margin_start (header, 6);
  gtk_expander_set_label_widget (GTK_EXPANDER (expander), header);

  GtkWidget *vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
  gtk_widget_set_margin_top (vbox, 6);
  GtkWidget *graph_w = GTK_WIDGET (load_graph_get_widget (graph));
  gtk_widget_set_size_request (graph_w, -1, 70);
  gtk_box_append (GTK_BOX (vbox), graph_w);

  for (auto &[name, value] : rows) {
    GtkWidget *row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start (row, 21);
    GtkWidget *name_w = gtk_label_new (name.c_str ());
    gtk_widget_set_halign (name_w, GTK_ALIGN_START);
    gtk_widget_set_size_request (name_w, 120, -1);
    gtk_box_append (GTK_BOX (row), name_w);
    gtk_box_append (GTK_BOX (row), GTK_WIDGET (value));
    gtk_box_append (GTK_BOX (vbox), row);
  }

  gtk_expander_set_child (GTK_EXPANDER (expander), vbox);
  gtk_box_append (container, expander);
}

void
add_temp_graph (GtkBox *box, const char *title,
                std::vector<std::string> paths,
                std::vector<std::string> line_labels,
                std::vector<GdkRGBA> colors)
{
  if (paths.empty ()) return;
  auto behavior = std::make_unique<TempBehavior> (paths, 20.0, 100.0, colors);
  TempBehavior *b = behavior.get ();
  LoadGraph *g = new LoadGraph (std::move (behavior));

  std::vector<std::pair<std::string, GtkLabel*>> rows;
  for (size_t i = 0; i < paths.size (); ++i)
    rows.emplace_back (line_labels[i], b->value_label (i));
  add_graph_section (box, title, g, rows);
  load_graph_start (g);
}

void
add_fan_graph (GtkBox *box, std::vector<std::string> paths,
               std::vector<std::string> line_labels,
               std::vector<GdkRGBA> colors)
{
  if (paths.empty ()) return;
  auto behavior = std::make_unique<FanBehavior> (paths, 0.0, 7000.0, colors);
  FanBehavior *b = behavior.get ();
  LoadGraph *g = new LoadGraph (std::move (behavior));

  std::vector<std::pair<std::string, GtkLabel*>> rows;
  for (size_t i = 0; i < paths.size (); ++i)
    rows.emplace_back (line_labels[i], b->value_label (i));
  add_graph_section (box, "Fan Speed", g, rows);
  load_graph_start (g);
}
}  // namespace

void
create_sensors_view (GsmApplication *, GtkBuilder *builder)
{
  GtkBox *box = GTK_BOX (gtk_builder_get_object (builder, "temps_box"));
  if (!box) return;

  auto &cfg = GsmApplication::get ()->config;
  GdkRGBA cpu_c = cfg.cpu_color[0];
  GdkRGBA mem_c = cfg.mem_color;
  GdkRGBA swap_c = cfg.swap_color;
  GdkRGBA net_in_c = cfg.net_in_color;
  GdkRGBA net_out_c = cfg.net_out_color;
  GdkRGBA disk_c = cfg.disk_read_color;

  std::string cpu_path = find_cpu_temp_path ();
  if (!cpu_path.empty ())
    add_temp_graph (box, "CPU Temperature", {cpu_path}, {"CPU"}, {cpu_c});

  std::string gpu_path = find_gpu_temp_path ();
  if (!gpu_path.empty ())
    add_temp_graph (box, "GPU Temperature", {gpu_path}, {"GPU"}, {disk_c});

  auto ram_paths = find_ram_temp_paths ();
  if (!ram_paths.empty ()) {
    std::vector<std::string> labels;
    std::vector<GdkRGBA> colors;
    for (size_t i = 0; i < ram_paths.size (); ++i) {
      labels.push_back ("DIMM " + std::to_string (i + 1));
      colors.push_back (i % 2 == 0 ? mem_c : swap_c);
    }
    add_temp_graph (box, "RAM Temperature", ram_paths, labels, colors);
  }

  auto fan_paths = find_fan_paths ();
  if (!fan_paths.empty ()) {
    std::vector<std::string> labels;
    std::vector<GdkRGBA> colors;
    for (size_t i = 0; i < fan_paths.size (); ++i) {
      labels.push_back ("Fan " + std::to_string (i + 1));
      colors.push_back (i % 2 == 0 ? net_in_c : net_out_c);
    }
    add_fan_graph (box, fan_paths, labels, colors);
  }

  if (gtk_widget_get_first_child (GTK_WIDGET (box)) == nullptr) {
    GtkWidget *msg = gtk_label_new ("No sensors detected.");
    gtk_box_append (box, msg);
  }
}
