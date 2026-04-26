#ifndef _GSM_GRAPH_BEHAVIORS_H_
#define _GSM_GRAPH_BEHAVIORS_H_

#include <gtk/gtk.h>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "load-graph.h"
#include "util.h"

// Shared behavior: many normalized scalar sensors on one graph.
// Subclasses override read_raw()/format_value()/format_axis().
class ScalarBehavior : public GraphBehavior {
public:
  ScalarBehavior (std::vector<std::string> paths,
                  double min, double max,
                  std::vector<GdkRGBA> colors)
    : paths_ (std::move (paths)),
      min_ (min), max_ (max),
      colors_ (std::move (colors)) {}

  void init (LoadGraph &g) override {
    g.n = paths_.size ();
    for (size_t i = 0; i < paths_.size (); ++i)
      value_labels_.push_back (init_tnum_label (10, GTK_ALIGN_START));
  }

  void sample (LoadGraph &g) override {
    double range = max_ - min_;
    for (size_t i = 0; i < paths_.size (); ++i) {
      double v = read_raw (paths_[i]);
      double frac = range > 0 ? (v - min_) / range : 0;
      if (frac < 0) frac = 0;
      if (frac > 1) frac = 1;
      g.data[0][i] = frac;

      char buf[32];
      format_value (buf, sizeof buf, v);
      gtk_label_set_text (value_labels_[i], buf);
    }
  }

  std::string caption (guint index, guint num_bars) override {
    double range = max_ - min_;
    double v = max_ - index * range / num_bars;
    char buf[32];
    format_axis (buf, sizeof buf, v);
    return buf;
  }

  GdkRGBA color (guint line) override {
    return colors_[line % colors_.size ()];
  }

  guint64 scale_max () override { return (guint64)max_; }

  GtkLabel *value_label (size_t i) const { return value_labels_.at (i); }

protected:
  virtual double read_raw (const std::string &path) = 0;
  virtual void   format_value (char *buf, size_t n, double v) = 0;
  virtual void   format_axis (char *buf, size_t n, double v) = 0;

  std::vector<std::string> paths_;
  double min_, max_;
  std::vector<GdkRGBA> colors_;
  std::vector<GtkLabel*> value_labels_;
};

// Reads millidegrees from /sys/class/hwmon/*/tempN_input, displays °C.
class TempBehavior : public ScalarBehavior {
public:
  using ScalarBehavior::ScalarBehavior;
protected:
  double read_raw (const std::string &path) override {
    FILE *f = fopen (path.c_str (), "r");
    double milli = 0.0;
    if (f) { fscanf (f, "%lf", &milli); fclose (f); }
    return milli / 1000.0;
  }
  void format_value (char *buf, size_t n, double v) override {
    g_snprintf (buf, n, "%.1f \u00b0C", v);
  }
  void format_axis (char *buf, size_t n, double v) override {
    g_snprintf (buf, n, "%.0f \u00b0C", v);
  }
};

// Reads RPM directly from fanN_input.
class FanBehavior : public ScalarBehavior {
public:
  using ScalarBehavior::ScalarBehavior;
protected:
  double read_raw (const std::string &path) override {
    FILE *f = fopen (path.c_str (), "r");
    double rpm = 0.0;
    if (f) { fscanf (f, "%lf", &rpm); fclose (f); }
    return rpm;
  }
  void format_value (char *buf, size_t n, double v) override {
    g_snprintf (buf, n, "%.0f RPM", v);
  }
  void format_axis (char *buf, size_t n, double v) override {
    g_snprintf (buf, n, "%.0f", v);
  }
};

// Reads an integer percentage (0..100) from a sysfs file (e.g. gpu_busy_percent).
class PercentBehavior : public ScalarBehavior {
public:
  using ScalarBehavior::ScalarBehavior;
protected:
  double read_raw (const std::string &path) override {
    FILE *f = fopen (path.c_str (), "r");
    double v = 0.0;
    if (f) { fscanf (f, "%lf", &v); fclose (f); }
    return v;
  }
  void format_value (char *buf, size_t n, double v) override {
    g_snprintf (buf, n, "%.0f %%", v);
  }
  void format_axis (char *buf, size_t n, double v) override {
    g_snprintf (buf, n, "%.0f %%", v);
  }
};

#endif
