/* -----------------------------------------------------------------------------
 * This file is part of SWIG, which is licensed as a whole under version 3
 * (or any later version) of the GNU General Public License. Some additional
 * terms also apply to certain portions of SWIG. The full details of the SWIG
 * license and copyrights can be found in the LICENSE and COPYRIGHT files
 * included with the SWIG source code as distributed by the SWIG developers
 * and at https://www.swig.org/legal.html.
 *
 * haskell.cxx
 *
 * Haskell language module for SWIG.  Values cross the C ABI as guest values
 * (SwigRV*, see Lib/guest/guestrun.swg) and the C++ side dispatches overloads,
 * as in the -rust module.  The Haskell side is a module <Top>.Internal (runtime,
 * entries resolved with dlsym on first use, class newtypes, typed functions),
 * a module <Top>.<Class> per class and a module <Top> with the free functions.
 * Overloads resolve at compile time through closed type families.
 * ----------------------------------------------------------------------------- */

#include "swigmod.h"
#include "cparse.h"
#include <ctype.h>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <algorithm>

static const char *usage = (char *) "\
Haskell Options (available with -haskell)\n\
     -hsmodule <name> - Top Haskell module (default: the capitalized module name)\n\
\n";

static String *hs_module = 0;

/* Reserved words; identifiers that collide get a trailing underscore */
static const char *hs_keywords[] = {
  "case", "class", "data", "default", "deriving", "do", "else", "foreign", "if", "import", "in", "infix", "infixl",
  "infixr", "instance", "let", "module", "newtype", "of", "then", "type", "where", "forall", "mdo", "rec", "proc", 0
};

static std::string replaceWord(const std::string &s, const std::string &w, const std::string &r);
static std::string paren(const std::string &t);
static std::string trim(const std::string &s);

class HASKELL : public Language {
public:
  HASKELL();
  virtual void main(int argc, char *argv[]);
  virtual int top(Node *n);
  virtual int functionWrapper(Node *n);
  virtual int variableWrapper(Node *n);
  virtual int constantWrapper(Node *n);
  virtual int classDirectorInit(Node *n);
  virtual int classDirectorEnd(Node *n);
  virtual int classDirectorConstructor(Node *n);
  virtual int classDirectorDefaultConstructor(Node *n);
  virtual int classDirectorMethod(Node *n, Node *parent, String *super);
  virtual int classDirectorDisown(Node *n);
  virtual int enumDeclaration(Node *n);
  virtual int enumvalueDeclaration(Node *n);
  virtual int classHandler(Node *n);
  virtual int destructorHandler(Node *n);
  virtual int insertDirective(Node *n);
  virtual int globalfunctionHandler(Node *n);
  virtual int memberfunctionHandler(Node *n);
  virtual int staticmemberfunctionHandler(Node *n);
  virtual int constructorHandler(Node *n);
  virtual int membervariableHandler(Node *n);

private:
  File *f_begin;
  String *f_runtime;
  String *f_header;
  String *f_wrappers;
  String *f_init;
  String *f_initbeforefunc;
  String *f_directors;
  String *f_directors_h;
  String *f_hs_runtime;
  String *f_hs_entries;
  String *f_hs_classes;
  String *f_hs_families;
  String *f_hs_funcs;
  String *f_hs_code;
  String *f_hs_top;
  String *module_name;
  String *class_name;
  Node *class_node;
  bool class_has_destructor;

  /* What the functions being wrapped are: set by the handlers */
  enum CallKind { CK_GLOBAL, CK_MEMBER, CK_STATIC, CK_CTOR, CK_VAR };
  CallKind cur_kind;
  String *cur_name;

  /* Names a module exports: (Haskell name, definition in the Internal module) */
  struct Export {
    std::string name, target;
    bool inherit;
  };
  std::map<Node *, std::vector<Export> > class_exports;
  std::vector<Node *> classes;
  std::vector<Node *> director_classes;
  void writeImplModule(Node *n);
  std::string qualifyType(const std::string &t);
  std::vector<Export> global_exports;
  std::set<std::string> global_names;
  /* SWIG type name -> delete entry, for objects in dynamic values */
  std::map<std::string, std::string> object_deleters;
  /* Director methods per class: name, argument types, return type */
  struct DirMethod {
    std::string name, ret;
    std::vector<std::string> args, names;
  };
  std::map<std::string, std::vector<DirMethod> > dir_methods;
  /* Enum values known at generation time; enum_next < 0 once an initializer is not a literal */
  std::map<std::string, long long> enum_values;
  long long enum_next;
  std::string fail_type;
  /* Wrapped classes derived (directly or not) from a class, by Haskell name */
  std::map<Node *, std::vector<std::string> > derived_classes;
  void collectDerived(Node *n);
  int sig_count;
  /* %feature("hs:class", "Name"): classes whose shared functions make a type class Name */
  std::map<std::string, std::vector<std::string> > families;
  std::map<std::string, std::string> family_super;
  std::map<std::string, std::vector<std::string> > family_supers;
  void collectFamilies(Node *n);
  /* Signature without type variables of a class's definition, for the type class methods */
  struct GenSig {
    std::string owner, sig;
  };
  std::map<std::string, GenSig> def_sigs;
  /* Type of each definition in the Internal module, for the signatures of the aliases */
  std::map<std::string, std::string> full_sigs;
  /* Haddock of each definition, from %feature("customdoc") or "docstring" */
  std::map<std::string, std::string> docs;
  std::string cur_doc;
  std::string haddock(Node *n);
  std::string qualifySig(const std::string &t);
  /* Haskell names of the classes with wrapped subclasses */
  std::set<std::string> based;
  bool concreteType(const std::string &t);
  std::set<std::string> defined;

  /* One overload as seen from Haskell */
  struct Overload {
    Node *n;
    int req, nin;
    bool pure, mut;
    std::vector<std::vector<std::string> > acc;
    std::vector<std::string> outs;
  };

  void dispatchFunction(Node *n);
  void addEntry(String *iname, String *wname, int num_returns, Node *n);
  void addOverloadEntry(String *wname);
  std::string hsIdent(const std::string &name);
  std::string hsTypeName(const std::string &name);
  std::string internalName(const std::string &hsname);
  SwigType *bareType(SwigType *t);
  String *lookupTypemap(const char *method, SwigType *t);
  std::string hsOut(SwigType *t);
  std::vector<std::string> hsAccept(SwigType *t);
  bool isPure(Node *n);
  bool isMutator(Node *n);
  std::set<Node *> copyable;
  std::set<Node *> has_copy;
  bool overloadInfo(Node *n, Overload &o);
  void emitTyped(Node *n, const std::string &ename, int num_returns);
  void emitGroup(std::vector<Overload> &ovs, const std::string &base, const std::string &ename, int num_returns, bool member);
  void emitForm(const std::string &hname, int k, const std::vector<Overload *> &cands, const std::string &ename, int num_returns, bool member);
  void addExport(const std::string &name, const std::string &target);
  void writeModule(const std::string &modname, const std::string &exports_head, const std::vector<Export> &exports, String *code = 0);

  const char *get_implicitconv_flag(Node *klass) {
    int conv = 0;
    if (klass && GetFlag(klass, "feature:implicitconv")) {
      conv = 1;
    }
    return conv ? "SWIG_POINTER_IMPLICIT_CONV" : "0";
  }
};

HASKELL::HASKELL() :
  f_begin(0), f_runtime(0), f_header(0), f_wrappers(0), f_init(0), f_initbeforefunc(0),
  f_directors(0), f_directors_h(0), f_hs_runtime(0), f_hs_entries(0), f_hs_classes(0), f_hs_families(0),
  f_hs_funcs(0), f_hs_code(0), f_hs_top(0), module_name(0), class_name(0), class_node(0), class_has_destructor(false),
  cur_kind(CK_GLOBAL), cur_name(0), enum_next(0), sig_count(0) {
  /* Directors: the constructor gets the Haskell closure as hidden first argument */
  Delete(none_comparison);
  none_comparison = NewString("$arg && $arg->kind == SWIG_RV_FUN");
  director_prot_ctor_code = NewString("");
  Printv(director_prot_ctor_code,
	 "if ( $comparison ) { /* subclassed */\n",
	 "  $director_new \n",
	 "} else {\n", "  SWIG_exception_fail(SWIG_RuntimeError, \"accessing abstract class or protected constructor\");\n", "}\n", NIL);
  director_multiple_inheritance = 1;
  directorLanguage();
}

void HASKELL::main(int argc, char *argv[]) {
  for (int i = 1; i < argc; i++) {
    if (!argv[i]) continue;
    if (strcmp(argv[i], "-help") == 0) {
      fputs(usage, stdout);
    } else if (strcmp(argv[i], "-hsmodule") == 0) {
      if (argv[i + 1]) {
	hs_module = NewString(argv[i + 1]);
	Swig_mark_arg(i);
	Swig_mark_arg(i + 1);
	i++;
      } else {
	Swig_arg_error();
      }
    }
  }
  SWIG_library_directory("haskell");
  Preprocessor_define("SWIGHASKELL 1", 0);
  SWIG_config_file("haskell.swg");
  allow_overloading();
}

/* snake_case and ALL_CAPS to lowerCamelCase: get_nz -> getNz, OP_ADD -> opAdd, T -> t */
static std::string lowerCamel(const std::string &s) {
  std::vector<std::string> w;
  std::string cur;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '_') {
      if (!cur.empty()) w.push_back(cur);
      cur.clear();
    } else {
      cur += s[i];
    }
  }
  if (!cur.empty()) w.push_back(cur);
  if (w.empty()) return s;
  std::string r;
  for (size_t i = 0; i < w.size(); ++i) {
    std::string x = w[i];
    bool caps = true;
    for (size_t k = 0; k < x.size(); ++k) if (islower((unsigned char)x[k])) caps = false;
    if (caps) for (size_t k = 1; k < x.size(); ++k) x[k] = (char)tolower((unsigned char)x[k]);
    x[0] = (char)(i == 0 ? tolower((unsigned char)x[0]) : toupper((unsigned char)x[0]));
    r += x;
  }
  return r;
}

std::string HASKELL::hsIdent(const std::string &name) {
  std::string r = lowerCamel(name);
  for (const char **k = hs_keywords; *k; ++k)
    if (r == *k) return r + "_";
  return r;
}

std::string HASKELL::hsTypeName(const std::string &name) {
  std::string r;
  for (size_t i = 0; i < name.size(); ++i) r += isalnum((unsigned char)name[i]) ? name[i] : '_';
  if (!r.empty()) r[0] = (char)toupper((unsigned char)r[0]);
  return r;
}

/* Definition in the Internal module: m'Class'name for members, g'name for free functions */
std::string HASKELL::internalName(const std::string &hsname) {
  if (class_node && cur_kind != CK_GLOBAL) return "m'" + hsTypeName(Char(class_name)) + "'" + hsname;
  return "g'" + hsname;
}

int HASKELL::top(Node *n) {
  module_name = Copy(Getattr(n, "name"));
  if (!hs_module) hs_module = NewString(hsTypeName(Char(module_name)).c_str());
  String *outfile = Getattr(n, "outfile");
  f_begin = NewFile(outfile, "w", SWIG_output_files());
  if (!f_begin) {
    FileErrorDisplay(outfile);
    Exit(EXIT_FAILURE);
  }
  f_runtime = NewString("");
  f_header = NewString("");
  f_wrappers = NewString("");
  f_init = NewString("");
  f_initbeforefunc = NewString("");
  f_directors = NewString("");
  f_directors_h = NewString("");
  f_hs_runtime = NewString("");
  f_hs_entries = NewString("");
  f_hs_classes = NewString("");
  f_hs_families = NewString("");
  f_hs_funcs = NewString("");
  f_hs_code = NewString("");
  f_hs_top = NewString("");

  Swig_register_filebyname("begin", f_begin);
  Swig_register_filebyname("runtime", f_runtime);
  Swig_register_filebyname("header", f_header);
  Swig_register_filebyname("wrapper", f_wrappers);
  Swig_register_filebyname("init", f_init);
  Swig_register_filebyname("initbeforefunc", f_initbeforefunc);
  Swig_register_filebyname("director", f_directors);
  Swig_register_filebyname("director_h", f_directors_h);
  Swig_register_filebyname("hsruntime", f_hs_runtime);
  Swig_register_filebyname("haskell", f_hs_code);
  /* Code in the top module, which exports its own definitions; Internal is imported qualified as I */
  Swig_register_filebyname("hstop", f_hs_top);

  Node *mod = Getattr(n, "module");
  Node *options = mod ? Getattr(mod, "options") : 0;
  if (options && Getattr(options, "directors"))
    allow_directors();

  Swig_banner(f_begin);
  Printf(f_runtime, "\n\n#ifndef SWIGHASKELL\n#define SWIGHASKELL\n#endif\n\n");

  /* Derived classes are known before any base is wrapped: a base parameter accepts them */
  collectDerived(n);
  collectFamilies(n);
  for (std::map<Node *, std::vector<std::string> >::iterator d = derived_classes.begin(); d != derived_classes.end(); ++d)
    if (Len(Getattr(d->first, "sym:name"))) based.insert(hsTypeName(Char(Getattr(d->first, "sym:name"))));

  Language::top(n);

  if (Swig_directors_enabled())
    Swig_insert_file("guest/director.swg", f_runtime);

  SwigType_emit_type_table(f_runtime, f_wrappers);

  Dump(f_runtime, f_begin);
  Dump(f_header, f_begin);
  Dump(f_directors_h, f_begin);
  Dump(f_directors, f_begin);
  Dump(f_wrappers, f_begin);
  Dump(f_initbeforefunc, f_begin);
  Printf(f_begin, "extern \"C\" SWIGEXPORT void swig_haskell_init() {\n");
  Printf(f_begin, "  static int loaded = 0;\n");
  Printf(f_begin, "  if (loaded) return;\n");
  Printf(f_begin, "  loaded = 1;\n");
  Printf(f_begin, "  SWIG_InitializeModule(0);\n");
  Dump(f_init, f_begin);
  Printf(f_begin, "}\n");

  /* Exports of each class: own definitions, then inherited ones not shadowed */
  std::map<Node *, std::vector<Export> > all_exports;
  for (size_t i = 0; i < classes.size(); ++i) {
    Node *c = classes[i];
    std::vector<Export> &all = all_exports[c];
    std::set<std::string> names;
    std::vector<Export> &own = class_exports[c];
    for (size_t k = 0; k < own.size(); ++k)
      if (names.insert(own[k].name).second) all.push_back(own[k]);
    /* Breadth-first over bases ("allbases" misses %template grandparents) */
    std::vector<Node *> queue(1, c);
    std::set<Node *> seen(queue.begin(), queue.end());
    for (size_t q = 0; q < queue.size(); ++q) {
      List *bases = Getattr(queue[q], "bases");
      for (int b = 0; bases && b < Len(bases); ++b) {
	Node *base = Getitem(bases, b);
	if (!seen.insert(base).second) continue;
	queue.push_back(base);
	std::vector<Export> &inh = class_exports[base];
	for (size_t k = 0; k < inh.size(); ++k)
	  if (inh[k].inherit && names.insert(inh[k].name).second) all.push_back(inh[k]);
      }
    }
  }

  /* Type classes: the overloads that resolve to the class type for every member are
     superclass equalities, the methods with one signature in every member are class methods */
  String *f_hs_tclasses = NewString("");
  std::map<std::string, std::vector<Export> > family_exports;
  for (std::map<std::string, std::vector<std::string> >::iterator f = families.begin(); f != families.end(); ++f) {
    const std::string &fam = f->first;
    const std::vector<std::string> &mem = f->second;
    std::map<std::string, Node *> node_of;
    for (size_t i = 0; i < classes.size(); ++i) node_of[hsTypeName(Char(Getattr(classes[i], "sym:name")))] = classes[i];
    bool complete = true;
    for (size_t i = 0; i < mem.size(); ++i) complete = complete && node_of.count(mem[i]);
    if (!complete || mem.empty()) continue;
    std::vector<std::pair<std::string, std::string> > methods;
    std::vector<Export> &first = all_exports[node_of[mem[0]]];
    for (size_t k = 0; k < first.size(); ++k) {
      std::string sig;
      bool ok = true;
      for (size_t i = 0; ok && i < mem.size(); ++i) {
	std::vector<Export> &ex = all_exports[node_of[mem[i]]];
	std::string target;
	for (size_t j = 0; j < ex.size(); ++j) if (ex[j].name == first[k].name) target = ex[j].target;
	std::map<std::string, GenSig>::iterator g = def_sigs.find(target);
	if (target.empty() || g == def_sigs.end()) {
	  ok = false;
	} else {
	  std::string si = g->second.owner == mem[i] ? replaceWord(g->second.sig, mem[i], "m") : g->second.sig;
	  if (i == 0) sig = si;
	  ok = si == sig;
	}
      }
      /* A signature without m would be ambiguous */
      if (ok && replaceWord(sig, "m", "") != sig) methods.push_back(std::make_pair(first[k].name, sig));
    }
    std::vector<std::string> supers;
    supers.push_back("ToRV m");
    supers.push_back("FromRV m");
    supers.push_back("forall n. LitDefault n m");
    if (family_super.count(fam)) supers.push_back(family_super[fam]);
    std::set<std::string> seen;
    std::vector<std::string> &fs = family_supers[fam];
    for (size_t i = 0; i < fs.size(); ++i) if (seen.insert(fs[i]).second) supers.push_back(fs[i]);
    Printf(f_hs_tclasses, "-- | %s", fam.c_str());
    for (size_t i = 0; i < mem.size(); ++i) Printf(f_hs_tclasses, "%s%s", i ? ", " : ": ", mem[i].c_str());
    Printf(f_hs_tclasses, "\nclass\n  ( ");
    for (size_t i = 0; i < supers.size(); ++i) Printf(f_hs_tclasses, "%s%s\n", i ? "  , " : "", supers[i].c_str());
    Printf(f_hs_tclasses, "  ) => %s m where\n", fam.c_str());
    for (size_t i = 0; i < methods.size(); ++i) {
      std::string k = "k'" + fam + "'" + methods[i].first;
      Printf(f_hs_tclasses, "  %s :: %s\n", k.c_str(), methods[i].second.c_str());
      full_sigs[k] = fam + " m => " + methods[i].second;
      Export e = { methods[i].first, k, false };
      family_exports[fam].push_back(e);
    }
    Printf(f_hs_tclasses, "\n");
    for (size_t i = 0; i < mem.size(); ++i) {
      Printf(f_hs_tclasses, "instance %s %s where\n", fam.c_str(), mem[i].c_str());
      std::vector<Export> &ex = all_exports[node_of[mem[i]]];
      for (size_t m = 0; m < methods.size(); ++m)
	for (size_t j = 0; j < ex.size(); ++j)
	  if (ex[j].name == methods[m].first) Printf(f_hs_tclasses, "  k'%s'%s = %s\n", fam.c_str(), methods[m].first.c_str(), ex[j].target.c_str());
      Printf(f_hs_tclasses, "\n");
    }
    if (!family_exports.count(fam)) family_exports[fam];
  }

  /* Haskell side: <Top>/Internal.hs */
  String *topdir = NewStringf("%s%s", SWIG_output_directory(), hs_module);
  Swig_new_subdirectory((String *)SWIG_output_directory(), hs_module);
  String *ifile = NewStringf("%s%sInternal.hs", topdir, SWIG_FILE_DELIMITER);
  File *f_hs = NewFile(ifile, "w", SWIG_output_files());
  if (!f_hs) {
    FileErrorDisplay(ifile);
    Exit(EXIT_FAILURE);
  }
  Printf(f_hs, "{-# LANGUAGE CPP, DataKinds, TypeFamilies, UndecidableInstances, TypeOperators, RankNTypes, FlexibleInstances, ExistentialQuantification,\n");
  Printf(f_hs, "             FlexibleContexts, ScopedTypeVariables, KindSignatures, PolyKinds, ForeignFunctionInterface,\n");
  Printf(f_hs, "             ConstraintKinds, UndecidableSuperClasses, QuantifiedConstraints #-}\n");
  Printf(f_hs, "{-# OPTIONS_GHC -Wno-unused-imports -Wno-missing-signatures #-}\n");
  Printf(f_hs, "-- This file was automatically generated by SWIG (https://www.swig.org).\n");
  Printf(f_hs, "-- Do not make changes to this file unless you know what you are doing.\n\n");
  Printf(f_hs, "module %s.Internal where\n\n", hs_module);
  Printf(f_hs, "%s\n", f_hs_runtime);
  String *lib = NewStringf("lib%s_haskell_wrap", module_name);
  String *env = NewStringf("%s_HASKELL_LIB", module_name);
  for (char *c = Char(env); *c; ++c) *c = (char)toupper((unsigned char)*c);
  Printf(f_hs, "swigLibEnv :: String\nswigLibEnv = \"%s\"\n\n", env);
  Printf(f_hs, "swigLibFile :: String\n#if defined(darwin_HOST_OS)\nswigLibFile = \"%s.dylib\"\n#else\nswigLibFile = \"%s.so\"\n#endif\n\n", lib, lib);
  Printf(f_hs, "swigInitName :: String\nswigInitName = \"swig_haskell_init\"\n\n");
  /* Delete entries by SWIG type name, for objects held by dynamic values */
  Printf(f_hs, "swigDeleter :: String -> Maybe Entry\nswigDeleter ty = case ty of\n");
  for (std::map<std::string, std::string>::iterator it = object_deleters.begin(); it != object_deleters.end(); ++it)
    Printf(f_hs, "  \"%s\" -> Just %s\n", it->first.c_str(), it->second.c_str());
  Printf(f_hs, "  _ -> Nothing\n\n");
  Printf(f_hs, "-- Entries\n\n%s\n", f_hs_entries);
  Printf(f_hs, "-- Classes\n\n%s\n", f_hs_classes);
  Printf(f_hs, "-- Overloads\n\n%s\n", f_hs_families);
  Printf(f_hs, "-- Functions\n\n%s\n", f_hs_funcs);
  Printf(f_hs, "-- Type classes\n\n%s\n", f_hs_tclasses);
  Delete(f_hs_tclasses);
  Printf(f_hs, "%s\n", f_hs_code);
  Delete(f_hs);
  Delete(ifile);
  Delete(lib);
  Delete(env);

  /* <Top>/<Class>.hs: the class and its methods, for qualified import */
  for (size_t i = 0; i < classes.size(); ++i) {
    std::string t = hsTypeName(Char(Getattr(classes[i], "sym:name")));
    /* The upcasts: the Is classes of the ancestors */
    std::string head = "I." + t + ", I.Is" + t + " (..)";
    std::vector<Node *> q(1, classes[i]);
    std::set<Node *> seen(q.begin(), q.end());
    for (size_t k = 0; k < q.size(); ++k) {
      List *bases = Getattr(q[k], "bases");
      for (int b = 0; bases && b < Len(bases); ++b) {
	Node *base = Getitem(bases, b);
	if (!seen.insert(base).second) continue;
	q.push_back(base);
	if (Len(Getattr(base, "sym:name")) && !GetFlag(base, "feature:ignore")) head += ", I.Is" + hsTypeName(Char(Getattr(base, "sym:name"))) + " (..)";
      }
    }
    writeModule(std::string(Char(hs_module)) + "." + t, head, all_exports[classes[i]]);
  }
  /* <Top>/<Class>/Impl.hs: overrides of the virtual methods of a director class */
  for (size_t i = 0; i < director_classes.size(); ++i) writeImplModule(director_classes[i]);
  /* <Top>/<Family>.hs: a type class over classes and the functions they share */
  for (std::map<std::string, std::vector<Export> >::iterator f = family_exports.begin(); f != family_exports.end(); ++f)
    writeModule(std::string(Char(hs_module)) + "." + f->first, "I." + f->first, f->second);

  /* modules.txt: the generated modules, one per line, e.g. for a .cabal file */
  {
    String *mfile = NewStringf("%smodules.txt", SWIG_output_directory());
    File *mf = NewFile(mfile, "w", SWIG_output_files());
    if (!mf) {
      FileErrorDisplay(mfile);
      Exit(EXIT_FAILURE);
    }
    Printf(mf, "%s\n%s.Internal\n", hs_module, hs_module);
    for (size_t i = 0; i < classes.size(); ++i) Printf(mf, "%s.%s\n", hs_module, hsTypeName(Char(Getattr(classes[i], "sym:name"))).c_str());
    for (size_t i = 0; i < director_classes.size(); ++i) Printf(mf, "%s.%s.Impl\n", hs_module, hsTypeName(Char(Getattr(director_classes[i], "sym:name"))).c_str());
    for (std::map<std::string, std::vector<Export> >::iterator f = family_exports.begin(); f != family_exports.end(); ++f) Printf(mf, "%s.%s\n", hs_module, f->first.c_str());
    Delete(mf);
    Delete(mfile);
  }

  /* <Top>.hs: classes, runtime types and free functions */
  std::string head = "module " + std::string(Char(hs_module)) + ", ";
  for (size_t i = 0; i < classes.size(); ++i) {
    std::string t = hsTypeName(Char(Getattr(classes[i], "sym:name")));
    head += "I." + t + ", I.Is" + t + " (..), ";
  }
  for (std::map<std::string, std::vector<Export> >::iterator f = family_exports.begin(); f != family_exports.end(); ++f) head += "I." + f->first + ", ";
  head += "I.Mutable, I.Copyable, I.thaw, I.freeze, I.modify, I.SwigError (..), I.SwigErrorKind (..), I.orThrow, I.Value (..), I.ToValue (..), I.ToRV, I.FromRV";
  writeModule(Char(hs_module), head, global_exports, f_hs_top);
  Delete(topdir);

  Delete(f_runtime);
  Delete(f_header);
  Delete(f_wrappers);
  Delete(f_init);
  Delete(f_initbeforefunc);
  Delete(f_directors);
  Delete(f_directors_h);
  Delete(f_begin);
  return SWIG_OK;
}

/* A Haskell type as written outside the Internal module */
std::string HASKELL::qualifyType(const std::string &t) {
  std::string out, w;
  std::set<std::string> cls;
  for (size_t i = 0; i < classes.size(); ++i) cls.insert(hsTypeName(Char(Getattr(classes[i], "sym:name"))));
  for (size_t i = 0; i <= t.size(); ++i) {
    char c = i < t.size() ? t[i] : ' ';
    if (isalnum((unsigned char)c) || c == '_' || c == '\'') {
      w += c;
      continue;
    }
    if (!w.empty()) {
      if (cls.count(w) || w == "Value") out += "I." + w;
      else if (w == "Map") out += "M.Map";
      else if (w == "Int" || w == "Double" || w == "Bool" || w == "String" || w == "Float") out += "P." + w;
      else out += w;
      w.clear();
    }
    if (i < t.size()) out += c;
  }
  return out;
}

/* Haddock comment of an overload set: text escaped, >>> examples and their results kept as such */
std::string HASKELL::haddock(Node *n) {
  String *doc = 0;
  if (checkAttribute(n, "feature:customdoc", "1")) {
    Node *head = Getattr(n, "sym:overloaded") ? Getattr(n, "sym:overloaded") : n;
    doc = Swig_document_function(head);
  } else if (Getattr(n, "feature:docstring")) {
    doc = Copy(Getattr(n, "feature:docstring"));
  }
  if (!doc || Len(doc) == 0) {
    Delete(doc);
    return "";
  }
  std::string s = Char(doc);
  Delete(doc);
  std::vector<std::string> lines;
  size_t a = 0;
  while (a <= s.size()) {
    size_t b = s.find('\n', a);
    if (b == std::string::npos) b = s.size();
    lines.push_back(s.substr(a, b - a));
    a = b + 1;
  }
  while (!lines.empty() && trim(lines.back()).empty()) lines.pop_back();
  std::string r;
  bool example = false;
  for (size_t i = 0; i < lines.size(); ++i) {
    std::string t = trim(lines[i]);
    std::string out;
    if (t.compare(0, 4, ">>> ") == 0) {
      example = true;
      out = t;
    } else if (example && !t.empty()) {
      out = t;
    } else {
      example = false;
      for (size_t k = 0; k < lines[i].size(); ++k) {
	char c = lines[i][k];
	if (strchr("/'`\"@<>*#\\$", c)) out += '\\';
	out += c;
      }
    }
    r += std::string(i == 0 ? "-- | " : "-- ") + out + "\n";
  }
  return r;
}

/* A signature as written outside the Internal module: Internal names as I.x */
std::string HASKELL::qualifySig(const std::string &t) {
  static const char *prelude[] = { "Int", "Double", "Bool", "String", "Integer", "Float", "Either", "Maybe", "IO", "Char", 0 };
  std::string out, w;
  for (size_t i = 0; i <= t.size(); ++i) {
    char c = i < t.size() ? t[i] : ' ';
    if (isalnum((unsigned char)c) || c == '_' || c == '\'') {
      w += c;
      continue;
    }
    if (!w.empty()) {
      if (!isupper((unsigned char)w[0])) {
	out += w;
      } else {
	bool p = false;
	for (const char **q = prelude; *q; ++q) p = p || w == *q;
	if (p) out += "P." + w;
	else if (w == "KnownNat") out += "TL." + w;
	else if (w == "Map") out += "M." + w;
	else if (w == "ST") out += "ST.ST";
	else out += "I." + w;
      }
      w.clear();
    }
    if (i < t.size()) out += c;
  }
  return out;
}

/* <Top>.<Class>.Impl: a record of optional overrides; a method left out runs the C++ implementation */
void HASKELL::writeImplModule(Node *n) {
  std::string sym = Char(Getattr(n, "sym:name"));
  std::string t = hsTypeName(sym);
  std::vector<DirMethod> &ms = dir_methods[sym];
  String *sdir = NewString(SWIG_output_directory());
  String *sub = NewStringf("%s%s%s", hs_module, SWIG_FILE_DELIMITER, t.c_str());
  Swig_new_subdirectory(sdir, sub);
  String *fname = NewStringf("%s%s%sImpl.hs", sdir, sub, SWIG_FILE_DELIMITER);
  File *f = NewFile(fname, "w", SWIG_output_files());
  if (!f) {
    FileErrorDisplay(fname);
    Exit(EXIT_FAILURE);
  }
  std::vector<std::string> fields;
  std::set<std::string> used;
  for (size_t i = 0; i < ms.size(); ++i) {
    std::string fn = hsIdent(ms[i].name);
    for (int k = 2; used.count(fn); ++k) fn = hsIdent(ms[i].name) + std::to_string(k);
    used.insert(fn);
    fields.push_back(fn);
  }
  std::string mod = std::string(Char(hs_module)) + "." + t + ".Impl";
  Printf(f, "{-# LANGUAGE NoImplicitPrelude #-}\n");
  Printf(f, "-- This file was automatically generated by SWIG (https://www.swig.org).\n");
  Printf(f, "-- Do not make changes to this file unless you know what you are doing.\n\n");
  Printf(f, "-- | Overrides of the virtual methods of %s; a method left out (Nothing) runs the C++ implementation\n", t.c_str());
  Printf(f, "module %s (%sImpl (..), defImpl, fromImpl, release) where\n\n", mod.c_str(), t.c_str());
  Printf(f, "import qualified %s.Internal as I\nimport qualified Prelude as P\nimport qualified Data.Map.Strict as M\nimport Prelude ((>>=), (>>))\n\n", hs_module);
  Printf(f, "data %sImpl = %sImpl", t.c_str(), t.c_str());
  for (size_t i = 0; i < ms.size(); ++i) {
    std::string ty;
    for (size_t a = 0; a < ms[i].args.size(); ++a) ty += qualifyType(ms[i].args[a]) + " -> ";
    ty += "P.IO " + paren(qualifyType(ms[i].ret));
    Printf(f, "\n  %s %s :: P.Maybe (%s)", i ? "," : "{", fields[i].c_str(), ty.c_str());
  }
  Printf(f, "%s\n\n", ms.empty() ? "" : "\n  }");
  Printf(f, "-- | No overrides\ndefImpl :: %sImpl\ndefImpl = %sImpl", t.c_str(), t.c_str());
  for (size_t i = 0; i < ms.size(); ++i) Printf(f, " P.Nothing");
  Printf(f, "\n\nimplFn :: %sImpl -> I.DirectorFn\nimplFn impl name args = case name of\n", t.c_str());
  for (size_t i = 0; i < ms.size(); ++i) {
    Printf(f, "  \"%s\" -> case %s impl of\n    P.Nothing -> P.return I.DirBase\n    P.Just g -> do\n", ms[i].name.c_str(), fields[i].c_str());
    std::string call = "g";
    for (size_t a = 0; a < ms[i].args.size(); ++a) {
      Printf(f, "      a%d <- I.take1 (args P.!! %d)\n", (int)a, (int)a);
      call += " a" + std::to_string(a);
    }
    Printf(f, "      r <- %s\n      P.return (I.DirValue r)\n", call.c_str());
  }
  Printf(f, "  _ -> P.return I.DirBase\n\n");
  Printf(f, "-- | A %s whose virtual methods run the overrides of impl. C++ objects made from it (a Function,\n", t.c_str());
  Printf(f, "-- an expression) refer to it without the garbage collector seeing it, so it is not collected:\n");
  Printf(f, "-- it lives until release\n");
  Printf(f, "fromImpl :: %sImpl -> P.IO I.%s\nfromImpl impl = I.directorRV (implFn impl) >>= \\f -> I.callIO I.e'new_%s [I.argRV f] 1 I.out1Unmanaged\n\n", t.c_str(), t.c_str(), sym.c_str());
  Printf(f, "-- | Deletes an object of fromImpl; nothing may use it afterwards\n");
  Printf(f, "release :: I.%s -> P.IO ()\nrelease = I.deleteNow I.e'delete_%s\n", t.c_str(), sym.c_str());
  Delete(f);
  Delete(fname);
  Delete(sdir);
  Delete(sub);
}

/* A module of aliases for definitions in the Internal module */
void HASKELL::writeModule(const std::string &modname, const std::string &exports_head, const std::vector<Export> &exports, String *code) {
  std::string path = std::string(Char(SWIG_output_directory()));
  std::string rel = modname;
  for (size_t i = 0; i < rel.size(); ++i) if (rel[i] == '.') rel[i] = SWIG_FILE_DELIMITER[0];
  path += rel + ".hs";
  String *fname = NewString(path.c_str());
  File *f = NewFile(fname, "w", SWIG_output_files());
  if (!f) {
    FileErrorDisplay(fname);
    Exit(EXIT_FAILURE);
  }
  Delete(fname);
  Printf(f, "{-# LANGUAGE NoImplicitPrelude, NoMonomorphismRestriction, DataKinds, TypeFamilies, FlexibleContexts, RankNTypes #-}\n");
  Printf(f, "{-# OPTIONS_GHC -Wno-missing-signatures #-}\n");
  Printf(f, "-- This file was automatically generated by SWIG (https://www.swig.org).\n");
  Printf(f, "-- Do not make changes to this file unless you know what you are doing.\n\n");
  Printf(f, "module %s\n  ( %s", modname.c_str(), exports_head.c_str());
  /* A module exporting itself needs no list of its definitions */
  if (exports_head.compare(0, 7, "module ") != 0)
    for (size_t i = 0; i < exports.size(); ++i) Printf(f, "\n  , %s", exports[i].name.c_str());
  Printf(f, "\n  ) where\n\nimport qualified %s.Internal as I\nimport qualified Prelude as P\nimport qualified GHC.TypeLits as TL\nimport qualified Data.Map.Strict as M\nimport qualified Control.Monad.ST as ST\n", hs_module);
  for (size_t i = 0; i < exports.size(); ++i) {
    std::map<std::string, std::string>::iterator g = full_sigs.find(exports[i].target);
    std::map<std::string, std::string>::iterator d = docs.find(exports[i].target);
    if (d != docs.end()) Printf(f, "\n%s", d->second.c_str());
    else Printf(f, "\n");
    if (g != full_sigs.end()) Printf(f, "%s :: %s\n", exports[i].name.c_str(), qualifySig(g->second).c_str());
    Printf(f, "%s = I.%s\n", exports[i].name.c_str(), exports[i].target.c_str());
  }
  if (code) Printf(f, "\n%s\n", code);
  Delete(f);
}

int HASKELL::insertDirective(Node *n) {
  return Language::insertDirective(n);
}

/* The entry of one overload wrapper (_wrap_f__SWIG_k): no dispatch, its own conversions */
void HASKELL::addOverloadEntry(String *wname) {
  String *ename = NewStringf("swighs%s", wname);
  Printf(f_wrappers, "extern \"C\" SWIGEXPORT int %s(int resc, SwigRV *resv[], int argc, SwigRV *argv[]) {\n", ename);
  Printf(f_wrappers, "  try {\n");
  Printf(f_wrappers, "    return %s(resc, resv, argc, argv);\n", wname);
  Printf(f_wrappers, "  } catch (const std::exception& e) {\n");
  Printf(f_wrappers, "    SWIG_Error(SWIG_RuntimeError, e.what());\n");
  Printf(f_wrappers, "  } catch (...) {\n");
  Printf(f_wrappers, "    SWIG_Error(SWIG_UnknownError, \"unknown C++ exception\");\n");
  Printf(f_wrappers, "  }\n");
  Printf(f_wrappers, "  return 1;\n");
  Printf(f_wrappers, "}\n\n");
  std::string e = "e'" + std::string(Char(wname));
  Printf(f_hs_entries, "{-# NOINLINE %s #-}\n%s :: Entry\n%s = entry \"%s\"\n", e.c_str(), e.c_str(), e.c_str(), ename);
  Delete(ename);
}

/* ------------------------------------------------------------
 * addEntry(): exported C trampoline and Haskell entry
 * ------------------------------------------------------------ */

void HASKELL::addEntry(String *iname, String *wname, int num_returns, Node *n) {
  String *ename = NewStringf("swighs_%s", iname);
  Printf(f_wrappers, "extern \"C\" SWIGEXPORT int %s(int resc, SwigRV *resv[], int argc, SwigRV *argv[]) {\n", ename);
  Printf(f_wrappers, "  try {\n");
  Printf(f_wrappers, "    return %s(resc, resv, argc, argv);\n", wname);
  Printf(f_wrappers, "  } catch (const std::exception& e) {\n");
  Printf(f_wrappers, "    SWIG_Error(SWIG_RuntimeError, e.what());\n");
  Printf(f_wrappers, "  } catch (...) {\n");
  Printf(f_wrappers, "    SWIG_Error(SWIG_UnknownError, \"unknown C++ exception\");\n");
  Printf(f_wrappers, "  }\n");
  Printf(f_wrappers, "  return 1;\n");
  Printf(f_wrappers, "}\n\n");

  std::string e = "e'" + std::string(Char(iname));
  Printf(f_hs_entries, "{-# NOINLINE %s #-}\n%s :: Entry\n%s = entry \"%s\"\n", e.c_str(), e.c_str(), e.c_str(), ename);
  if (n)
    emitTyped(n, e, num_returns);
  Delete(ename);
}

/* ------------------------------------------------------------
 * functionWrapper(): as in the MATLAB module, with SwigRV* values
 * ------------------------------------------------------------ */

int HASKELL::functionWrapper(Node *n) {
  Parm *p;
  String *tm;
  int j;

  String *nodeType = Getattr(n, "nodeType");
  int constructor = (!Cmp(nodeType, "constructor"));
  int destructor = (!Cmp(nodeType, "destructor"));
  String *storage = Getattr(n, "storage");

  bool overloaded = !!Getattr(n, "sym:overloaded");
  bool last_overload = overloaded && !Getattr(n, "sym:nextSibling");
  String *iname = Getattr(n, "sym:name");
  String *wname = Swig_name_wrapper(iname);
  String *overname = Copy(wname);
  SwigType *d = Getattr(n, "type");
  ParmList *l = Getattr(n, "parms");

  if (!overloaded && !addSymbol(iname, n))
    return SWIG_ERROR;

  if (overloaded)
    Append(overname, Getattr(n, "sym:overname"));

  Wrapper *f = NewWrapper();
  Printf(f->def, "SWIGINTERN int %s(int resc, SwigRV *resv[], int argc, SwigRV *argv[]) {", overname);

  emit_parameter_variables(l, f);
  emit_attach_parmmaps(l, f);
  Setattr(n, "wrap:parms", l);

  int num_arguments = emit_num_arguments(l);
  int num_required = emit_num_required(l);
  int varargs = emit_isvarargs(l);
  char source[64];

  if (destructor) {
    Append(f->code, "int is_owned = 0;\n");
  }

  Printf(f->code, "if (!SWIG_check_num_args(\"%s\",argc,%i,%i,%i)) " "{\n SWIG_fail;\n }\n", iname, num_arguments, num_required, varargs);
  if (num_arguments == 0 && num_required == 0) {
    Printf(f->code, "(void)argv;\n");
  } else if (constructor && num_arguments == 1 && num_required == 1) {
    if (Cmp(storage, "explicit") == 0) {
      Node *parent = Swig_methodclass(n);
      if (GetFlag(parent, "feature:implicitconv")) {
	String *desc = NewStringf("SWIGTYPE%s", SwigType_manglestr(Getattr(n, "type")));
	Printf(f->code, "if (SWIG_CheckImplicit(%s)) SWIG_fail;\n", desc);
	Delete(desc);
      }
    }
  }
  // Check if owned here, before possibly disowning in the typemaps
  if (destructor) {
    Append(f->code, "is_owned = argv[0] && argv[0]->kind == SWIG_RV_PTR && argv[0]->own;\n");
  }

  for (j = 0, p = l; j < num_arguments; ++j) {
    while (checkAttribute(p, "tmap:in:numinputs", "0")) {
      p = Getattr(p, "tmap:in:next");
    }

    SwigType *pt = Getattr(p, "type");

    String *tm = Getattr(p, "tmap:in");
    if (tm) {
      sprintf(source, "argv[%d]", j);
      Setattr(p, "emit:input", source);

      Replaceall(tm, "$source", Getattr(p, "emit:input"));
      Replaceall(tm, "$input", Getattr(p, "emit:input"));
      Replaceall(tm, "$target", Getattr(p, "lname"));

      if (Getattr(p, "wrap:disown") || (Getattr(p, "tmap:in:disown"))) {
	Replaceall(tm, "$disown", "SWIG_POINTER_DISOWN");
      } else {
	Replaceall(tm, "$disown", "0");
      }

      if (Getattr(p, "tmap:in:implicitconv")) {
	const char *convflag = "0";
	if (!Getattr(p, "hidden")) {
	  SwigType *ptype = Getattr(p, "type");
	  convflag = get_implicitconv_flag(classLookup(ptype));
	}
	Replaceall(tm, "$implicitconv", convflag);
	Setattr(p, "implicitconv", convflag);
      }

      String *getargs = NewString("");
      if (j >= num_required)
	Printf(getargs, "if (%d<argc) {\n%s\n}", j, tm);
      else
	Printv(getargs, tm, NIL);
      Printv(f->code, getargs, "\n", NIL);
      Delete(getargs);

      p = Getattr(p, "tmap:in:next");
      continue;
    } else {
      Swig_warning(WARN_TYPEMAP_IN_UNDEF, input_file, line_number, "Unable to use type %s as a function argument.\n", SwigType_str(pt, 0));
      break;
    }
  }

  // Check for trailing varargs
  if (varargs) {
    if (p && (tm = Getattr(p, "tmap:in"))) {
      Replaceall(tm, "$input", "varargs");
      Printv(f->code, tm, "\n", NIL);
    }
  }

  // Insert constraint checking code
  for (p = l; p;) {
    if ((tm = Getattr(p, "tmap:check"))) {
      Replaceall(tm, "$target", Getattr(p, "lname"));
      Printv(f->code, tm, "\n", NIL);
      p = Getattr(p, "tmap:check:next");
    } else {
      p = nextSibling(p);
    }
  }

  // Insert cleanup code
  String *cleanup = NewString("");
  for (p = l; p;) {
    if ((tm = Getattr(p, "tmap:freearg"))) {
      if (Getattr(p, "tmap:freearg:implicitconv")) {
	const char *convflag = "0";
	if (!Getattr(p, "hidden")) {
	  SwigType *ptype = Getattr(p, "type");
	  convflag = get_implicitconv_flag(classLookup(ptype));
	}
	if (strcmp(convflag, "0") == 0) {
	  tm = 0;
	}
      }
      if (tm && (Len(tm) != 0)) {
	Replaceall(tm, "$source", Getattr(p, "lname"));
	Printv(cleanup, tm, "\n", NIL);
      }
      p = Getattr(p, "tmap:freearg:next");
    } else {
      p = nextSibling(p);
    }
  }

  // Total number of function outputs, including return value
  int num_returns = 1;

  // Insert argument output code
  String *outarg = NewString("");
  for (p = l; p;) {
    if ((tm = Getattr(p, "tmap:argout"))) {
      Replaceall(tm, "$source", Getattr(p, "lname"));
      Replaceall(tm, "$target", "if (--resc>=0) *resv++");
      Replaceall(tm, "$result", "if (--resc>=0) *resv++");
      Replaceall(tm, "$arg", Getattr(p, "emit:input"));
      Replaceall(tm, "$input", Getattr(p, "emit:input"));
      Printv(outarg, tm, "\n", NIL);
      p = Getattr(p, "tmap:argout:next");
      num_returns++;
    } else {
      p = nextSibling(p);
    }
  }

  Setattr(n, "wrap:name", overname);

  /* A call from Haskell on a director object runs the C++ implementation */
  int director_method = is_member_director(n) && !is_smart_pointer() && !destructor;
  if (director_method) {
    Wrapper_add_local(f, "director", "Swig::Director *director = 0");
    Append(f->code, "director = SWIG_DIRECTOR_CAST(arg1);\n");
    Wrapper_add_local(f, "upcall", "bool upcall = false");
    Append(f->code, "upcall = (director != 0);\n");
  }
  Swig_director_emit_dynamic_cast(n, f);

  if (destructor) {
    Append(f->code, "if (is_owned) {\n");
  }
  String *actioncode = emit_action(n);
  if (destructor) {
    Append(actioncode, "}\n");
  }

  Wrapper_add_local(f, "_out", "SwigRV * _out");

  // Return the function value
  if ((tm = Swig_typemap_lookup_out("out", n, Swig_cresult_name(), f, actioncode))) {
    // Check if void return
    if (SwigType_issimple(d)) {
      String *typestr = SwigType_str(d, 0);
      if (Strcmp(typestr, "void") == 0)
	num_returns--;
      Delete(typestr);
    }

    Replaceall(tm, "$source", Swig_cresult_name());
    Replaceall(tm, "$target", "_out");
    Replaceall(tm, "$result", "_out");

    if (GetFlag(n, "feature:new"))
      Replaceall(tm, "$owner", "SWIG_POINTER_OWN");
    else
      Replaceall(tm, "$owner", "0");

    Printf(f->code, "%s\n", tm);
    // First output is stored even if resc==0
    Printf(f->code, "if (_out) --resc, *resv++ = _out;\n");
    Delete(tm);
  } else {
    Swig_warning(WARN_TYPEMAP_OUT_UNDEF, input_file, line_number, "Unable to use return type %s in function %s.\n", SwigType_str(d, 0), iname);
  }
  emit_return_variable(n, d, f);

  Printv(f->code, outarg, NIL);
  Printv(f->code, cleanup, NIL);

  if (GetFlag(n, "feature:new")) {
    if ((tm = Swig_typemap_lookup("newfree", n, Swig_cresult_name(), 0))) {
      Replaceall(tm, "$source", Swig_cresult_name());
      Printf(f->code, "%s\n", tm);
    }
  }

  if ((tm = Swig_typemap_lookup("ret", n, Swig_cresult_name(), 0))) {
    Replaceall(tm, "$source", Swig_cresult_name());
    Replaceall(tm, "$result", "_outv");
    Printf(f->code, "%s\n", tm);
    Delete(tm);
  }
  Setattr(n, "hs:num_returns", NewStringf("%d", num_returns));

  Printf(f->code, "return 0;\n");
  Printf(f->code, "fail:\n");

  if (checkAttribute(n, "feature:customdoc", "1")) {
    String *protoType = NewString("");
    Printf(protoType, "    \"    ");
    Swig_prototype(n, protoType, "style_error");
    Printf(protoType, "\\n\"\n");
    Printf(f->code, "if (SWIG_lasterror_code == SWIG_TypeError) {\n");
    Printf(f->code, "std::string type_name = SWIG_Guest_ArgsTypeDesc(argc, argv);\n");
    Printf(f->code, "SWIG_Error_Format(SWIG_RuntimeError, \"No matching function for overload function '%s'.\"\n", Getattr(n, "sym:name"));
    Printf(f->code, "   \"  Prototype:\\n\"\n%s\n     \"  You have: %%s\", type_name.c_str());\n", protoType);
    Printf(f->code, "}\n");
    Delete(protoType);
  }

  Printv(f->code, cleanup, NIL);
  Printf(f->code, "return 1;\n");
  Printf(f->code, "}\n");

  /* Substitute the cleanup code */
  Replaceall(f->code, "$cleanup", cleanup);

  Replaceall(f->code, "$symname", iname);
  Wrapper_print(f, f_wrappers);
  DelWrapper(f);

  /* Each overload is also an entry: a call the type families resolved skips the C++ dispatcher */
  if (overloaded) addOverloadEntry(overname);
  if (last_overload) {
    dispatchFunction(n);
  } else if (!overloaded) {
    addEntry(iname, wname, num_returns, n);
  }

  if (destructor)
    class_has_destructor = true;

  Delete(overname);
  Delete(wname);
  Delete(cleanup);
  Delete(outarg);

  return SWIG_OK;
}

/* ------------------------------------------------------------
 * dispatchFunction(): C++-side overload resolution
 * ------------------------------------------------------------ */

void HASKELL::dispatchFunction(Node *n) {
  Wrapper *f = NewWrapper();

  String *iname = Getattr(n, "sym:name");
  String *wname = Swig_name_wrapper(iname);
  int maxargs;
  bool check_emitted = false;
  String *dispatch = Swig_overload_dispatch(n, "return %s(resc,resv,argc,argv);", &maxargs, &check_emitted);

  bool customdoc = checkAttribute(n, "feature:customdoc", "1");

  String *protoTypes;
  if (customdoc) {
    protoTypes = Swig_prototypes_error(n);
  } else {
    Node *sibl = n;
    while (Getattr(sibl, "sym:previousSibling"))
      sibl = Getattr(sibl, "sym:previousSibling");
    protoTypes = NewString("");
    do {
      String *fulldecl = Swig_name_decl(sibl);
      Printf(protoTypes, "\n\"    %s\\n\"", fulldecl);
      Delete(fulldecl);
    } while ((sibl = Getattr(sibl, "sym:nextSibling")));
  }

  /* Most outputs of any overload */
  int num_returns = 0;
  Node *sibl = n;
  while (Getattr(sibl, "sym:previousSibling"))
    sibl = Getattr(sibl, "sym:previousSibling");
  do {
    String *nr = Getattr(sibl, "hs:num_returns");
    if (nr && atoi(Char(nr)) > num_returns)
      num_returns = atoi(Char(nr));
  } while ((sibl = Getattr(sibl, "sym:nextSibling")));

  Printf(f->def, "SWIGINTERN int %s(int resc, SwigRV *resv[], int argc, SwigRV *argv[]) {", wname);
  Printv(f->code, dispatch, "\n", NIL);

  if (customdoc)
    Printf(f->code, "std::string type_name = SWIG_Guest_ArgsTypeDesc(argc, argv);\n");
  Printf(f->code, "SWIG_Error_Format(SWIG_RuntimeError, \"No matching function for overload function '%s'.\"\n", iname);
  if (customdoc) {
    Printf(f->code, "   \"  Possible prototypes are:\\n\"\n%s\n     \"  You have: %%s\", type_name.c_str());\n", protoTypes);
  } else {
    Printf(f->code, "   \"  Possible C/C++ prototypes are:\\n\"%s);\n", protoTypes);
  }
  Printf(f->code, "return 1;\n");
  Printv(f->code, "}\n", NIL);

  Wrapper_print(f, f_wrappers);
  addEntry(iname, wname, num_returns, n);
  DelWrapper(f);
  Delete(dispatch);
  Delete(wname);
  Delete(protoTypes);
}

/* ------------------------------------------------------------
 * variableWrapper(): getter (and setter) functions
 * ------------------------------------------------------------ */

int HASKELL::variableWrapper(Node *n) {
  return Language::variableWrapper(n);
}

/* ------------------------------------------------------------
 * Enums: track values so they become Haskell constants
 * ------------------------------------------------------------ */

int HASKELL::enumDeclaration(Node *n) {
  enum_next = 0;
  return Language::enumDeclaration(n);
}

int HASKELL::enumvalueDeclaration(Node *n) {
  String *ev = Getattr(n, "enumvalue");
  if (ev) {
    char *end;
    long long v = strtoll(Char(ev), &end, 0);
    std::map<std::string, long long>::iterator it = enum_values.find(Char(ev));
    if (*end == 0 && end != Char(ev)) enum_next = v;
    else if (it != enum_values.end()) enum_next = it->second;
    else enum_next = -1;
  }
  if (enum_next >= 0) {
    enum_values[Char(Getattr(n, "sym:name"))] = enum_next;
    enum_values[Char(Getattr(n, "name"))] = enum_next;
    enum_next++;
  }
  return Language::enumvalueDeclaration(n);
}

/* ------------------------------------------------------------
 * constantWrapper(): one getter function per constant
 * ------------------------------------------------------------ */

int HASKELL::constantWrapper(Node *n) {
  String *name = Getattr(n, "name");
  String *symname = Getattr(n, "sym:name");
  SwigType *type = Getattr(n, "type");
  String *rawval = Getattr(n, "rawval");
  String *value = rawval ? rawval : Getattr(n, "value");
  String *cppvalue = Getattr(n, "cppvalue");
  String *tm;

  if (!addSymbol(symname, n))
    return SWIG_ERROR;

  if (SwigType_type(type) == T_MPOINTER) {
    String *wname = Swig_name_wrapper(symname);
    String *str = SwigType_str(type, wname);
    Printf(f_header, "static %s = %s;\n", str, value);
    Delete(str);
    value = wname;
  }
  if ((tm = Swig_typemap_lookup("constcode", n, name, 0))) {
    Replaceall(tm, "$source", value);
    Replaceall(tm, "$target", name);
    Replaceall(tm, "$value", CPlusPlus && cppvalue ? cppvalue : value);
    Replaceall(tm, "$nsname", symname);
    String *cname = NewStringf("constant_%s", symname);
    String *wname = Swig_name_wrapper(cname);
    Printf(f_wrappers, "SWIGINTERN int %s(int resc, SwigRV *resv[], int argc, SwigRV *argv[]) {\n", wname);
    Printf(f_wrappers, "  (void)resc; (void)argc; (void)argv;\n");
    Printf(f_wrappers, "  *resv = %s\n", tm);
    Printf(f_wrappers, "  return 0;\n");
    Printf(f_wrappers, "}\n");
    addEntry(cname, wname, 1, 0);
    /* A literal when the value is known here, else a call */
    std::string hs = hsIdent(Char(symname));
    std::map<std::string, long long>::iterator ev = enum_values.find(Char(symname));
    std::string out = hsOut(type);
    if (!global_names.count(hs)) {
      std::string def = "c'" + std::string(Char(symname));
      if (ev != enum_values.end()) {
	Printf(f_hs_funcs, "%s :: Int\n%s = %lld\n\n", def.c_str(), def.c_str(), ev->second);
	full_sigs[def] = "Int";
      } else if (!out.empty()) {
	Printf(f_hs_funcs, "{-# NOINLINE %s #-}\n%s :: %s\n%s = pureCall e'%s [] 1 out1\n\n", def.c_str(), def.c_str(), out.c_str(), def.c_str(), Char(cname));
	full_sigs[def] = out;
      } else {
	def.clear();
      }
      if (!def.empty()) {
	global_names.insert(hs);
	Export e = { hs, def, false };
	global_exports.push_back(e);
      }
    }
    Delete(wname);
    Delete(cname);
  } else {
    Swig_warning(WARN_TYPEMAP_CONST_UNDEF, input_file, line_number, "Unsupported constant value.\n");
    return SWIG_NOWRAP;
  }
  return SWIG_OK;
}


/* ------------------------------------------------------------
 * Directors: virtual methods call the Haskell closure of the object
 * ------------------------------------------------------------ */

static SwigType *rvPointerType() {
  SwigType *t = NewString("SwigRV");
  SwigType_add_pointer(t);
  return t;
}

int HASKELL::classDirectorInit(Node *n) {
  String *declaration = Swig_director_declaration(n);
  Printf(f_directors_h, "\n%s\npublic:\n", declaration);
  Delete(declaration);
  return Language::classDirectorInit(n);
}

int HASKELL::classDirectorEnd(Node *n) {
  Printf(f_directors_h, "};\n\n");
  return Language::classDirectorEnd(n);
}

int HASKELL::classDirectorConstructor(Node *n) {
  Node *parent = Getattr(n, "parentNode");
  String *decl = Getattr(n, "decl");
  String *supername = Swig_class_name(parent);
  String *classname = NewStringf("SwigDirector_%s", supername);
  ParmList *superparms = Getattr(n, "parms");
  /* Skip the hidden self argument if constructorHandler already added it */
  if (superparms && Getattr(superparms, "name") && Cmp(Getattr(superparms, "name"), "self") == 0 && Strstr(Getattr(superparms, "type"), "SwigRV"))
    superparms = nextSibling(superparms);
  ParmList *parms = CopyParmList(superparms);
  Parm *p = NewParm(rvPointerType(), NewString("self"), n);
  set_nextSibling(p, parms);
  parms = p;
  if (!Getattr(n, "defaultargs")) {
    Wrapper *w = NewWrapper();
    String *basetype = Getattr(parent, "classtype");
    String *target = Swig_method_decl(0, decl, classname, parms, 0);
    String *call = Swig_csuperclass_call(0, basetype, superparms);
    Printf(w->def, "%s::%s: %s, Swig::Director(self) {\n}\n", classname, target, call);
    Wrapper_print(w, f_directors);
    Delete(target);
    Delete(call);
    DelWrapper(w);
    target = Swig_method_decl(0, decl, classname, parms, 1);
    Printf(f_directors_h, "    %s;\n", target);
    Delete(target);
  }
  Delete(classname);
  Delete(supername);
  Delete(parms);
  return Language::classDirectorConstructor(n);
}

int HASKELL::classDirectorDefaultConstructor(Node *n) {
  String *classname = Swig_class_name(n);
  Printf(f_directors, "SwigDirector_%s::SwigDirector_%s(SwigRV *self) : Swig::Director(self) {\n}\n", classname, classname);
  Printf(f_directors_h, "    SwigDirector_%s(SwigRV *self);\n", classname);
  Delete(classname);
  return Language::classDirectorDefaultConstructor(n);
}

int HASKELL::classDirectorDisown(Node *n) {
  (void)n;
  return SWIG_OK;
}

int HASKELL::classDirectorMethod(Node *n, Node *parent, String *super) {
  String *decl = Getattr(n, "decl");
  String *name = Getattr(n, "name");
  String *classname = Getattr(parent, "sym:name");
  String *c_classname = Getattr(parent, "name");
  String *symname = Getattr(n, "sym:name");
  ParmList *l = Getattr(n, "parms");
  String *returntype = Getattr(n, "type");
  bool pure_virtual = Cmp(Getattr(n, "storage"), "virtual") == 0 && Cmp(Getattr(n, "value"), "0") == 0;
  bool ignored_method = GetFlag(n, "feature:ignore") ? true : false;
  bool is_void = !Cmp(returntype, "void") && !SwigType_ispointer_return(decl);

  Wrapper *w = NewWrapper();
  String *pclassname = NewStringf("SwigDirector_%s", classname);
  String *qualified_name = NewStringf("%s::%s", pclassname, name);
  SwigType *rtype = Getattr(n, "conversion_operator") ? 0 : Getattr(n, "classDirectorMethods:type");
  String *target = Swig_method_decl(rtype, decl, qualified_name, l, 0);
  Printf(w->def, "%s {", target);
  Delete(target);
  target = Swig_method_decl(rtype, decl, name, l, 1);
  String *declaration = NewStringf("    virtual %s;\n", target);
  Delete(target);

  String *super_call = Swig_method_call(super, l);
  String *base_code = NewString("");
  if (pure_virtual)
    Printf(base_code, "Swig::DirectorPureVirtualException::raise(\"Attempted to invoke pure virtual method %s::%s\");\n", SwigType_namestr(c_classname), SwigType_namestr(name));
  else
    Printf(base_code, is_void ? "%s;\nreturn;\n" : "return %s;\n", super_call);

  int status = SWIG_OK;
  DirMethod dm;
  dm.name = Char(name);
  if (ignored_method) {
    Printv(w->code, base_code, NIL);
  } else {
    if (!is_void) {
      String *cres = SwigType_lstr(returntype, "c_result");
      Printf(w->code, "%s;\n", cres);
      Delete(cres);
    }
    Swig_director_parms_fixup(l);
    Swig_typemap_attach_parms("in", l, 0);
    Swig_typemap_attach_parms("directorin", l, w);
    String *wrap_args = NewString("");
    String *arglist = NewString("");
    int idx = 0;
    for (Parm *p = l; p;) {
      if (checkAttribute(p, "tmap:in:numinputs", "0")) {
	p = Getattr(p, "tmap:in:next");
	continue;
      }
      String *tm = Getattr(p, "tmap:directorin");
      if (!tm) {
	Swig_warning(WARN_TYPEMAP_DIRECTORIN_UNDEF, input_file, line_number, "Unable to use type %s as a function argument in director method %s::%s (not overridable from Haskell).\n",
		     SwigType_str(Getattr(p, "type"), 0), SwigType_namestr(c_classname), SwigType_namestr(name));
	status = SWIG_NOWRAP;
	break;
      }
      char source[32];
      sprintf(source, "obj%d", idx++);
      tm = Copy(tm);
      Replaceall(tm, "$input", source);
      Replaceall(tm, "$owner", "0");
      Printf(wrap_args, "SwigRV *%s = 0;\n%s\n", source, tm);
      Printf(arglist, "%s%s", Len(arglist) ? ", " : "", source);
      dm.args.push_back(hsOut(Getattr(p, "type")));
      dm.names.push_back(Getattr(p, "name") ? hsIdent(Char(Getattr(p, "name"))) : "");
      Delete(tm);
      p = Getattr(p, "tmap:directorin:next");
    }
    String *out_code = NewString("");
    if (status == SWIG_OK && !is_void) {
      String *tm = Swig_typemap_lookup("directorout", n, "c_result", w);
      if (!tm) {
	Swig_warning(WARN_TYPEMAP_DIRECTOROUT_UNDEF, input_file, line_number, "Unable to use return type %s in director method %s::%s (not overridable from Haskell).\n",
		     SwigType_str(returntype, 0), SwigType_namestr(c_classname), SwigType_namestr(name));
	status = SWIG_NOWRAP;
      } else {
	Replaceall(tm, "$input", "swig_upres");
	Replaceall(tm, "$result", "c_result");
	Printv(out_code, tm, "\n", NIL);
      }
      dm.ret = hsOut(returntype);
    }
    if (status == SWIG_OK) {
      Printv(w->code, wrap_args, NIL);
      if (idx)
	Printf(w->code, "SwigRV *swig_argv[%d] = {%s};\n", idx, arglist);
      else
	Printf(w->code, "SwigRV **swig_argv = 0;\n");
      Printf(w->code, "Swig::UpcallGuard swig_guard(swig_get_self());\n");
      Printf(w->code, "SwigRV *swig_upres = Swig::upcall(swig_get_self(), \"%s\", %d, swig_argv);\n", name, idx);
      Printf(w->code, "if (swig_upres->kind == SWIG_RV_BASE) {\ndelete swig_upres;\n%s}\n", base_code);
      /* %feature("director:cancel"): C++ to run when the override was cancelled (an asynchronous exception) */
      String *cancel = Getattr(n, "feature:director:cancel");
      Printf(w->code, "if (swig_upres->kind == SWIG_RV_ERR) {\nstd::string swig_msg = swig_upres->str;\n");
      if (cancel && Len(cancel)) {
	String *code = Copy(cancel);
	Replaceall(code, "$message", "swig_msg");
	Printf(w->code, "bool swig_cancelled = swig_upres->cancelled;\ndelete swig_upres;\nif (swig_cancelled) {\n%s\n}\n", code);
	Delete(code);
      } else {
	Printf(w->code, "delete swig_upres;\n");
      }
      Printf(w->code, "throw Swig::DirectorMethodException(swig_msg);\n}\n");
      Printf(w->code, "try {\n%s} catch (...) {\ndelete swig_upres;\nthrow;\n}\n", out_code);
      Printf(w->code, "delete swig_upres;\n");
      if (!is_void) {
	String *rettype = SwigType_str(returntype, 0);
	Printf(w->code, "return (%s) c_result;\n", rettype);
	Delete(rettype);
      }
    }
    Delete(wrap_args);
    Delete(arglist);
    Delete(out_code);
  }
  if (status != SWIG_OK) {
    /* Not overridable: the director class keeps the C++ implementation */
    DelWrapper(w);
    Delete(declaration);
    Delete(base_code);
    Delete(super_call);
    Delete(pclassname);
    Delete(qualified_name);
    return SWIG_OK;
  }
  Append(w->code, "}\n");
  Replaceall(w->code, "$symname", symname);
  Wrapper_print(w, f_directors);
  Printv(f_directors_h, declaration, NIL);
  if (!ignored_method) {
    bool mappable = (is_void || !dm.ret.empty());
    for (size_t i = 0; i < dm.args.size(); ++i) mappable = mappable && !dm.args[i].empty();
    if (is_void) dm.ret = "()";
    if (mappable) dir_methods[Char(classname)].push_back(dm);
  }
  DelWrapper(w);
  Delete(declaration);
  Delete(base_code);
  Delete(super_call);
  Delete(pclassname);
  Delete(qualified_name);
  return SWIG_OK;
}

/* ------------------------------------------------------------
 * Handlers: record what kind of function is being wrapped
 * ------------------------------------------------------------ */

int HASKELL::globalfunctionHandler(Node *n) {
  /* Static member functions are wrapped through here too */
  if (cur_kind != CK_STATIC) {
    cur_kind = CK_GLOBAL;
    cur_name = Getattr(n, "sym:name");
  }
  return Language::globalfunctionHandler(n);
}

int HASKELL::memberfunctionHandler(Node *n) {
  cur_kind = CK_MEMBER;
  cur_name = Getattr(n, "sym:name");
  int r = Language::memberfunctionHandler(n);
  cur_kind = CK_GLOBAL;
  return r;
}

int HASKELL::staticmemberfunctionHandler(Node *n) {
  cur_kind = CK_STATIC;
  cur_name = Getattr(n, "sym:name");
  int r = Language::staticmemberfunctionHandler(n);
  cur_kind = CK_GLOBAL;
  return r;
}

int HASKELL::constructorHandler(Node *n) {
  cur_kind = CK_CTOR;
  cur_name = Getattr(n, "sym:name");
  if (Swig_directorclass(n)) {
    /* Hidden first argument: the closure implementing the virtual methods */
    Parm *self = NewParm(rvPointerType(), NewString("self"), n);
    set_nextSibling(self, Getattr(n, "parms"));
    Setattr(n, "parms", self);
    Setattr(n, "wrap:self", "1");
    Delete(self);
  }
  int r = Language::constructorHandler(n);
  cur_kind = CK_GLOBAL;
  return r;
}

int HASKELL::membervariableHandler(Node *n) {
  cur_kind = CK_VAR;
  cur_name = Getattr(n, "sym:name");
  int r = Language::membervariableHandler(n);
  cur_kind = CK_GLOBAL;
  return r;
}

/* ------------------------------------------------------------
 * Helpers
 * ------------------------------------------------------------ */

static std::string trim(const std::string &s) {
  size_t a = s.find_first_not_of(" \t\n");
  if (a == std::string::npos) return "";
  size_t b = s.find_last_not_of(" \t\n");
  return s.substr(a, b - a + 1);
}

/* Split at sep outside of <>, () and [] */
static std::vector<std::string> splitTop(const std::string &s, char sep) {
  std::vector<std::string> r;
  int depth = 0;
  std::string cur;
  for (size_t i = 0; i < s.size(); ++i) {
    char c = s[i];
    if (c == '<' || c == '(' || c == '[') depth++;
    if (c == '>' || c == ')' || c == ']') depth--;
    if (c == sep && depth == 0) {
      r.push_back(trim(cur));
      cur.clear();
    } else {
      cur += c;
    }
  }
  if (!trim(cur).empty()) r.push_back(trim(cur));
  return r;
}

static bool startsWith(const std::string &s, const char *p) {
  return s.compare(0, strlen(p), p) == 0;
}

SwigType *HASKELL::bareType(SwigType *t) {
  SwigType *s = Copy(t);
  if (SwigType_isreference(s)) SwigType_del_reference(s);
  SwigType *q = SwigType_strip_qualifiers(s);
  Delete(s);
  if (SwigType_ispointer(q)) {
    SwigType_del_pointer(q);
    SwigType *q2 = SwigType_strip_qualifiers(q);
    Delete(q);
    q = q2;
  }
  return q;
}

String *HASKELL::lookupTypemap(const char *method, SwigType *t) {
  Parm *p = NewParmWithoutFileLineInfo(t, "x");
  String *tm = Swig_typemap_lookup(method, p, "", 0);
  tm = tm ? Copy(tm) : 0;
  Delete(p);
  return tm;
}

/* Template arguments of a template type */
static List *templateArgs(SwigType *r) {
  String *ta = SwigType_templateargs(r);
  String *inner = NewStringWithSize(Char(ta) + 1, Len(ta) - 2);
  List *args = SwigType_parmlist(inner);
  Delete(inner);
  Delete(ta);
  return args;
}

/* s with each whole word w replaced by r */
static std::string replaceWord(const std::string &s, const std::string &w, const std::string &r) {
  std::string out;
  for (size_t i = 0; i < s.size();) {
    bool start = i == 0 || !(isalnum((unsigned char)s[i - 1]) || s[i - 1] == '\'' || s[i - 1] == '_');
    size_t e = i + w.size();
    bool end = e >= s.size() || !(isalnum((unsigned char)s[e]) || s[e] == '\'' || s[e] == '_');
    if (start && end && s.compare(i, w.size(), w) == 0) {
      out += r;
      i = e;
    } else {
      out += s[i++];
    }
  }
  return out;
}

/* Members of each %feature("hs:class") type class, and the extra superclasses of %feature("hs:class:super") */
void HASKELL::collectFamilies(Node *n) {
  for (Node *c = firstChild(n); c; c = nextSibling(c)) {
    if (Cmp(nodeType(c), "import") == 0 || Cmp(nodeType(c), "template") == 0) continue;
    if (Cmp(nodeType(c), "class") == 0) {
      /* A public copy constructor: Name(const Name&) */
      for (Node *m = firstChild(c); m; m = nextSibling(m)) {
	if (Cmp(nodeType(m), "constructor") != 0) continue;
	if (Getattr(m, "access") && Cmp(Getattr(m, "access"), "public") != 0) continue;
	ParmList *l = Getattr(m, "parms");
	if (!l || nextSibling(l)) continue;
	SwigType *b = bareType(Getattr(l, "type"));
	if (classLookup(b) == c) has_copy.insert(c);
	Delete(b);
      }
    }
    String *f = Cmp(nodeType(c), "class") == 0 && Len(Getattr(c, "sym:name")) && !GetFlag(c, "feature:ignore") ? Getattr(c, "feature:hs:class") : 0;
    if (f) {
      families[Char(f)].push_back(hsTypeName(Char(Getattr(c, "sym:name"))));
      String *sup = Getattr(c, "feature:hs:class:super");
      if (sup) family_super[Char(f)] = Char(sup);
    }
    collectFamilies(c);
  }
}

/* Records each wrapped class under all its ancestors */
void HASKELL::collectDerived(Node *n) {
  for (Node *c = firstChild(n); c; c = nextSibling(c)) {
    /* Imported declarations and template definitions get no proxy */
    if (Cmp(nodeType(c), "import") == 0 || Cmp(nodeType(c), "template") == 0) continue;
    if (Cmp(nodeType(c), "class") == 0 && Len(Getattr(c, "sym:name")) && !GetFlag(c, "feature:ignore")) {
      std::vector<Node *> q(1, c);
      std::set<Node *> seen(q.begin(), q.end());
      for (size_t i = 0; i < q.size(); ++i) {
	List *bases = Getattr(q[i], "bases");
	for (int b = 0; bases && b < Len(bases); ++b) {
	  Node *base = Getitem(bases, b);
	  if (!seen.insert(base).second) continue;
	  q.push_back(base);
	  derived_classes[base].push_back(Char(Getattr(c, "sym:name")));
	}
      }
    }
    collectDerived(c);
  }
}
/* ------------------------------------------------------------
 * Haskell types of C++ types
 * ------------------------------------------------------------ */

/* Parenthesized if it is an application, e.g. Map String DM */
static std::string paren(const std::string &t) {
  if (t.find(' ') == std::string::npos || t[0] == '[' || t[0] == '(') return t;
  return "(" + t + ")";
}

/* Containers nested in a Haskell type */
static int nesting(const std::string &t) {
  int n = 0;
  for (size_t i = 0; i < t.size(); ++i) if (t[i] == '[' || t[i] == '(') n++;
  for (size_t i = t.find("Map "); i != std::string::npos; i = t.find("Map ", i + 1)) n++;
  return n;
}

/* Kind of a Haskell type, as the Kind family of the runtime computes it */
static std::string kindOf(std::string t) {
  t = trim(t);
  if (t == "Double" || t == "Float") return "KF64";
  if (t == "Int" || t == "Int64" || t == "Integer") return "KI64";
  if (t == "Bool") return "KBool";
  if (t == "String") return "KStr";
  if (t == "Value") return "KValue";
  if (t == "()") return "KUnit";
  if (startsWith(t, "[") && t[t.size() - 1] == ']') return "(KList " + kindOf(t.substr(1, t.size() - 2)) + ")";
  if (startsWith(t, "Map String ")) return "(KMap " + kindOf(t.substr(11)) + ")";
  if (startsWith(t, "(") && t[t.size() - 1] == ')') {
    std::vector<std::string> a = splitTop(t.substr(1, t.size() - 2), ',');
    if (a.size() == 2) return "(KPair " + kindOf(a[0]) + " " + kindOf(a[1]) + ")";
    if (a.size() == 1) return kindOf(a[0]);
  }
  return t;
}

/* Built from numbers, booleans and strings only: an argument of this type can be spelled out */
static bool plainType(const std::string &t) {
  std::string k = kindOf(t);
  std::string w;
  for (size_t i = 0; i <= k.size(); ++i) {
    char c = i < k.size() ? k[i] : ' ';
    if (c == ' ' || c == '(' || c == ')') {
      if (!w.empty() && w != "KF64" && w != "KI64" && w != "KBool" && w != "KStr" && w != "KList" && w != "KMap" && w != "KPair") return false;
      w.clear();
    } else {
      w += c;
    }
  }
  return true;
}

/* Built from numbers, booleans, strings and classes without wrapped subclasses */
bool HASKELL::concreteType(const std::string &t) {
  std::string k = kindOf(t);
  std::string w;
  for (size_t i = 0; i <= k.size(); ++i) {
    char c = i < k.size() ? k[i] : ' ';
    if (c == ' ' || c == '(' || c == ')') {
      if (!w.empty() && w != "KF64" && w != "KI64" && w != "KBool" && w != "KStr" && w != "KList" && w != "KMap" && w != "KPair" && w != "KValue") {
	if (w[0] == 'K' || based.count(w)) return false;
      }
      w.clear();
    } else {
      w += c;
    }
  }
  return true;
}

/* Haskell type returned for a C++ type, or "" if unknown */
std::string HASKELL::hsOut(SwigType *t) {
  SwigType *b = bareType(t);
  std::string out;
  String *tm = lookupTypemap("hstype", b);
  if (tm) {
    out = Char(tm);
  } else {
    SwigType *r = SwigType_typedef_resolve_all(b);
    if (SwigType_isenum(r)) {
      out = "Int";
    } else if (SwigType_istemplate(r)) {
      String *prefix = SwigType_templateprefix(r);
      List *args = templateArgs(r);
      if (Strcmp(prefix, "std::vector") == 0 && Len(args) >= 1) {
	std::string e = hsOut(Getitem(args, 0));
	if (!e.empty()) out = "[" + e + "]";
      } else if (Strcmp(prefix, "std::map") == 0 && Len(args) >= 2) {
	std::string k = hsOut(Getitem(args, 0)), v = hsOut(Getitem(args, 1));
	if (k == "String" && !v.empty()) out = "Map String " + paren(v);
      } else if (Strcmp(prefix, "std::pair") == 0 && Len(args) == 2) {
	std::string a = hsOut(Getitem(args, 0)), c = hsOut(Getitem(args, 1));
	if (!a.empty() && !c.empty()) out = "(" + a + ", " + c + ")";
      }
      Delete(prefix);
      Delete(args);
    }
    if (out.empty()) {
      Node *cls = classLookup(b);
      if (cls && Len(Getattr(cls, "sym:name")) && !GetFlag(cls, "feature:ignore")) out = hsTypeName(Char(Getattr(cls, "sym:name")));
    }
    Delete(r);
  }
  Delete(tm);
  Delete(b);
  return out;
}

/* Haskell types accepted for a C++ type: {"*"} for anything, {} if unknown */
std::vector<std::string> HASKELL::hsAccept(SwigType *t) {
  SwigType *b = bareType(t);
  std::vector<std::string> acc;
  String *tm = lookupTypemap("hsaccept", b);
  if (tm) {
    acc = splitTop(Char(tm), '|');
    for (size_t i = 0; i < acc.size(); ++i) if (acc[i] == "Any") acc = std::vector<std::string>(1, "*");
  } else {
    SwigType *r = SwigType_typedef_resolve_all(b);
    if (SwigType_isenum(r)) {
      acc.push_back("Int");
    } else if (SwigType_istemplate(r)) {
      String *prefix = SwigType_templateprefix(r);
      List *args = templateArgs(r);
      if (Strcmp(prefix, "std::vector") == 0 && Len(args) >= 1) {
	std::vector<std::string> e = hsAccept(Getitem(args, 0));
	if (e.size() == 1 && e[0] == "*") acc = e;
	else for (size_t i = 0; i < e.size(); ++i) if (nesting(e[i]) <= 1) acc.push_back("[" + e[i] + "]");
      } else if (Strcmp(prefix, "std::map") == 0 && Len(args) >= 2) {
	std::vector<std::string> v = hsAccept(Getitem(args, 1));
	if (hsOut(Getitem(args, 0)) == "String" && !v.empty()) {
	  if (!(v.size() == 1 && v[0] == "*"))
	    for (size_t i = 0; i < v.size(); ++i) if (nesting(v[i]) == 0) acc.push_back("Map String " + paren(v[i]));
	  acc.push_back("Map String Value");
	}
      } else if (Strcmp(prefix, "std::pair") == 0 && Len(args) == 2) {
	std::vector<std::string> a = hsAccept(Getitem(args, 0)), c = hsAccept(Getitem(args, 1));
	if (!a.empty() && !c.empty()) {
	  if (a[0] == "*" || c[0] == "*") acc.push_back("*");
	  else acc.push_back("(" + a[0] + ", " + c[0] + ")");
	}
      }
      Delete(prefix);
      Delete(args);
    }
    if (acc.empty()) {
      Node *cls = classLookup(b);
      if (cls && Len(Getattr(cls, "sym:name")) && !GetFlag(cls, "feature:ignore")) {
	acc.push_back(hsTypeName(Char(Getattr(cls, "sym:name"))));
	/* As in C++, a derived object binds to a base reference or pointer */
	std::map<Node *, std::vector<std::string> >::iterator d = derived_classes.find(cls);
	if (d != derived_classes.end()) acc.insert(acc.end(), d->second.begin(), d->second.end());
      }
    }
    Delete(r);
  }
  Delete(tm);
  Delete(b);
  return acc;
}

/* ------------------------------------------------------------
 * Typed Haskell functions
 * ------------------------------------------------------------ */

/* %feature("hs:pure"): no side effects, so no IO; never for a non-const method or
   in a class with %feature("hs:pure", "0") */
bool HASKELL::isPure(Node *n) {
  if (!GetFlag(n, "feature:hs:pure")) return false;
  if (class_node) {
    String *cf = Getattr(class_node, "feature:hs:pure");
    if (cf && Strcmp(cf, "0") == 0) return false;
  }
  if (cur_kind == CK_MEMBER) {
    String *q = Getattr(n, "qualifier");
    if (!q || !Strstr(q, "const")) return false;
  }
  if (cur_kind == CK_VAR) {
    std::string iname = Char(Getattr(n, "sym:name"));
    if (iname.size() > 4 && iname.compare(iname.size() - 4, 4, "_set") == 0) return false;
  }
  /* A class without a copy constructor is stateful: each construction is a new object, in IO */
  if (cur_kind == CK_CTOR && class_node && (!has_copy.count(class_node) || Swig_directorclass(class_node))) return false;
  /* Nothing to compute: a void function runs for its effect */
  SwigType *rt = Getattr(n, "type");
  if (cur_kind != CK_CTOR && rt && SwigType_type(rt) == T_VOID) {
    ParmList *l = Getattr(n, "wrap:parms");
    bool outs = false;
    for (Parm *p = l; p; p = nextSibling(p)) outs = outs || Getattr(p, "tmap:argout");
    if (!outs) return false;
  }
  return true;
}

/* A non-const method of a class of values (%feature("hs:pure") not "0"): it may only change a
   private copy, a Mutable in ST */
bool HASKELL::isMutator(Node *n) {
  if (!class_node || !GetFlag(n, "feature:hs:pure")) return false;
  String *cf = Getattr(class_node, "feature:hs:pure");
  if (!cf || Strcmp(cf, "0") == 0) return false;
  /* Without a copy constructor there is no private copy, and a director object holds host code:
     the object is stateful, changed in IO */
  if (!has_copy.count(class_node) || Swig_directorclass(class_node)) return false;
  if (cur_kind == CK_MEMBER) {
    String *q = Getattr(n, "qualifier");
    return !q || !Strstr(q, "const");
  }
  if (cur_kind == CK_VAR) {
    std::string iname = Char(Getattr(n, "sym:name"));
    return iname.size() > 4 && iname.compare(iname.size() - 4, 4, "_set") == 0;
  }
  return false;
}

/* Inputs, defaults and outputs of an overload; false if a type has no Haskell mapping */
bool HASKELL::overloadInfo(Node *n, Overload &o) {
  o.n = n;
  o.req = 0;
  o.nin = 0;
  o.pure = isPure(n);
  o.mut = isMutator(n);
  ParmList *l = Getattr(n, "wrap:parms");
  bool skip_self = cur_kind == CK_MEMBER || (cur_kind == CK_VAR && !Getattr(n, "staticmembervariableHandler:sym:name") && l && Getattr(l, "self"));
  bool defaults = false;
  for (Parm *p = l; p; p = nextSibling(p)) {
    if (skip_self) {
      skip_self = false;
      continue;
    }
    if (Getattr(p, "tmap:argout")) {
      std::string r = hsOut(Getattr(p, "type"));
      if (r.empty()) {
	fail_type = Char(SwigType_str(Getattr(p, "type"), 0));
	return false;
      }
      o.outs.push_back(r);
    }
    if (checkAttribute(p, "tmap:in:numinputs", "0")) continue;
    std::vector<std::string> a = hsAccept(Getattr(p, "type"));
    if (a.empty()) {
      fail_type = Char(SwigType_str(Getattr(p, "type"), 0));
      return false;
    }
    o.acc.push_back(a);
    if (Getattr(p, "value")) defaults = true;
    if (!defaults) o.req++;
    o.nin++;
  }
  SwigType *rt = Getattr(n, "type");
  std::string ret;
  if (cur_kind == CK_CTOR) {
    ret = hsTypeName(Char(class_name));
  } else if (rt && SwigType_type(rt) != T_VOID) {
    ret = hsOut(rt);
    if (ret.empty()) {
      fail_type = Char(SwigType_str(rt, 0));
      return false;
    }
  }
  if (!ret.empty()) o.outs.insert(o.outs.begin(), ret);
  return true;
}

static std::string outType(const std::vector<std::string> &outs) {
  if (outs.empty()) return "()";
  if (outs.size() == 1) return outs[0];
  std::string s = "(";
  for (size_t i = 0; i < outs.size(); ++i) s += std::string(i ? ", " : "") + outs[i];
  return s + ")";
}

static std::string joined(const std::vector<std::string> &v) {
  std::string s;
  for (size_t i = 0; i < v.size(); ++i) s += v[i] + "|";
  return s;
}

void HASKELL::addExport(const std::string &name, const std::string &target) {
  if (class_node && cur_kind != CK_GLOBAL) {
    Export e = { name, target, cur_kind != CK_CTOR };
    class_exports[class_node].push_back(e);
  } else if (global_names.insert(name).second) {
    Export e = { name, target, false };
    global_exports.push_back(e);
  }
}

/* One Haskell function taking k arguments, resolving among cands (in rank order).
   A position whose candidates all take the same numbers, booleans or strings is
   spelled out; the others are type variables resolved by closed type families:
   per position, the kind of the argument maps to the candidates accepting it. */
void HASKELL::emitForm(const std::string &hname, int k, const std::vector<Overload *> &cands, const std::string &ename, int num_returns, bool member) {
  std::string def = internalName(hname);
  if (!defined.insert(def).second) {
    Printf(f_hs_funcs, "-- %s: defined above\n\n", def.c_str());
    return;
  }
  bool pure = true, either = false, mut = false;
  for (size_t c = 0; c < cands.size(); ++c) pure = pure && cands[c]->pure;
  for (size_t c = 0; c < cands.size(); ++c) mut = mut || cands[c]->mut;
  if (mut) pure = false;
  /* %feature("hs:either"): failures are a Left, not an exception */
  for (size_t c = 0; c < cands.size(); ++c) either = either || GetFlag(cands[c]->n, "feature:hs:either");

  /* Outputs: one type for all candidates, or one output whose type depends on the candidate */
  std::string common = outType(cands[0]->outs);
  size_t nouts = cands[0]->outs.size();
  for (size_t c = 1; c < cands.size(); ++c) {
    if (outType(cands[c]->outs) != common) common.clear();
    if (cands[c]->outs.size() != nouts) nouts = (size_t)-1;
  }
  if (common.empty() && (nouts == (size_t)-1 || nouts == 0)) {
    Printf(f_hs_funcs, "-- %s: candidates differ in their number of outputs\n\n", def.c_str());
    return;
  }

  char key[32];
  sprintf(key, "F%d", sig_count++);
  std::vector<std::string> params, args, constraints, vars;
  if (member && mut) {
    params.push_back("Mutable st " + hsTypeName(Char(class_name)));
    args.push_back("arg s");
  } else if (member && !based.count(hsTypeName(Char(class_name)))) {
    /* No wrapped subclasses: self is the class itself, so literals resolve (SX.nonzero 1) */
    params.push_back(hsTypeName(Char(class_name)));
    args.push_back("arg s");
  } else if (member) {
    params.push_back("s");
    args.push_back("arg s");
    constraints.push_back("Is" + hsTypeName(Char(class_name)) + " s");
  }
  std::vector<std::string> sels;
  std::vector<std::pair<std::map<std::string, std::vector<size_t> >, std::vector<size_t> > > posinfo;
  std::vector<std::string> plain_params;
  for (int i = 0; i < k; ++i) {
    char a[16];
    sprintf(a, "a%d", i);
    bool same = true;
    for (size_t c = 1; c < cands.size(); ++c) same = same && joined(cands[c]->acc[i]) == joined(cands[0]->acc[i]);
    const std::vector<std::string> &acc0 = cands[0]->acc[i];
    args.push_back(std::string("arg ") + a);
    /* One type for every candidate: spelled out, so that literals resolve through Num etc.;
       a class with wrapped subclasses takes them through its Is class */
    if (same && acc0[0] != "*" && based.count(acc0[0])) {
      vars.push_back(a);
      params.push_back(a);
      constraints.push_back("Is" + acc0[0] + " " + a);
      continue;
    }
    if (same && acc0[0] != "*" && concreteType(acc0[0])) {
      params.push_back(paren(acc0[0]));
      plain_params.push_back(paren(acc0[0]));
      continue;
    }
    vars.push_back(a);
    params.push_back(a);
    constraints.push_back(std::string("ToRV ") + a);
    bool all_any = true;
    for (size_t c = 0; c < cands.size(); ++c) all_any = all_any && cands[c]->acc[i][0] == "*";
    if (all_any) continue;
    /* Candidates by kind; candidates taking anything are in every list */
    std::map<std::string, std::vector<size_t> > km;
    std::vector<size_t> any;
    for (size_t c = 0; c < cands.size(); ++c) {
      if (cands[c]->acc[i][0] == "*") {
	any.push_back(c);
	continue;
      }
      for (size_t m = 0; m < cands[c]->acc[i].size(); ++m) {
	std::vector<size_t> &v = km[kindOf(cands[c]->acc[i][m])];
	if (v.empty() || v.back() != c) v.push_back(c);
      }
    }
    std::string fam = std::string(key) + "'P" + std::to_string(i);
    Printf(f_hs_families, "type family %s (k :: Type) :: [Nat] where\n", fam.c_str());
    for (std::map<std::string, std::vector<size_t> >::iterator it = km.begin(); it != km.end(); ++it) {
      std::vector<size_t> l = it->second;
      l.insert(l.end(), any.begin(), any.end());
      std::sort(l.begin(), l.end());
      std::string ls;
      for (size_t j = 0; j < l.size(); ++j) ls += (j ? ", " : "") + std::to_string(l[j]);
      Printf(f_hs_families, "  %s %s = '[%s]\n", fam.c_str(), it->first.c_str(), ls.c_str());
    }
    std::string ls;
    for (size_t j = 0; j < any.size(); ++j) ls += (j ? ", " : "") + std::to_string(any[j]);
    Printf(f_hs_families, "  %s k = '[%s]\n", fam.c_str(), ls.c_str());
    sels.push_back(fam + " (Kind " + a + ")");
    posinfo.push_back(std::make_pair(km, any));
  }

  /* Literals: the open positions default to the types of the first candidate taking numbers there */
  {
    std::set<std::string> members;
    for (std::map<std::string, std::vector<std::string> >::iterator f = families.begin(); f != families.end(); ++f)
      members.insert(f->second.begin(), f->second.end());
    std::vector<int> fam_pos;
    for (int i = 0, p = 0; i < k; ++i) {
      std::string a = "a" + std::to_string(i);
      if (std::find(vars.begin(), vars.end(), a) == vars.end()) continue;
      bool all_any = true;
      for (size_t c = 0; c < cands.size(); ++c) all_any = all_any && cands[c]->acc[i][0] == "*";
      if (!all_any) fam_pos.push_back(i);
      (void)p;
    }
    /* The numeric type a candidate takes at a position, or "" */
    std::vector<std::vector<std::string> > num(cands.size(), std::vector<std::string>(fam_pos.size()));
    for (size_t c = 0; c < cands.size(); ++c)
      for (size_t q = 0; q < fam_pos.size(); ++q) {
	const std::vector<std::string> &acc = cands[c]->acc[fam_pos[q]];
	for (size_t m = 0; num[c][q].empty() && m < acc.size(); ++m) {
	  std::string kd = kindOf(acc[m]);
	  if (!plainType(acc[m])) continue;
	  if (kd.find("KF64") != std::string::npos) num[c][q] = "Double";
	  else if (kd.find("KI64") != std::string::npos) num[c][q] = "Int";
	}
      }
    std::vector<std::string> dflt(fam_pos.size());
    /* The first candidate taking numbers at every open position, else per position the first taking one there */
    for (size_t c = 0; !fam_pos.empty() && c < cands.size() && dflt[0].empty(); ++c) {
      bool all = true;
      for (size_t q = 0; q < fam_pos.size(); ++q) all = all && !num[c][q].empty();
      if (all) dflt = num[c];
    }
    if (!fam_pos.empty() && dflt[0].empty())
      for (size_t q = 0; q < fam_pos.size(); ++q)
	for (size_t c = 0; dflt[q].empty() && c < cands.size(); ++c) dflt[q] = num[c][q];
    /* Only where no candidate takes a wrapped class: polymorphic code (generic over Matrix m, local
       helpers without signatures) never passes a type variable there, so defaulting cannot capture it */
    for (size_t q = 0; q < fam_pos.size(); ++q) {
      /* Values: Double where some candidate takes one there (interpolant values), Int otherwise */
      if (cur_kind != CK_CTOR && dflt[q] == "Int")
	for (size_t c2 = 0; c2 < cands.size(); ++c2)
	  if (num[c2][q] == "Double") dflt[q] = "Double";
      bool takes_class = false;
      for (size_t c2 = 0; c2 < cands.size(); ++c2)
	for (size_t m = 0; m < cands[c2]->acc[fam_pos[q]].size(); ++m)
	  takes_class = takes_class || !plainType(cands[c2]->acc[fam_pos[q]][m]);
      /* Constructors default too (DM.newWith 3 4, DM.new 0.5), except at lists of type class members:
	 expressions, as in Function.new "f" [x] [e] in generic code */
      bool member_list = false;
      for (size_t c2 = 0; c2 < cands.size(); ++c2)
	for (size_t m = 0; m < cands[c2]->acc[fam_pos[q]].size(); ++m) {
	  const std::string &a = cands[c2]->acc[fam_pos[q]][m];
	  if (a.size() > 2 && a[0] == '[' && members.count(a.substr(1, a.size() - 2))) member_list = true;
	}
      bool ctor = cur_kind == CK_CTOR && !member_list;
      if ((!takes_class || ctor) && !dflt[q].empty()) constraints.push_back("LitDefault " + dflt[q] + " a" + std::to_string(fam_pos[q]));
    }
    (void)members;
  }

  std::string vlist;
  for (size_t i = 0; i < vars.size(); ++i) vlist += " " + vars[i];
  std::string result = common;
  if (!sels.empty()) {
    /* The first candidate accepting every argument */
    std::string inter = sels[0];
    for (size_t i = 1; i < sels.size(); ++i) inter = "Inter (" + inter + ") (" + sels[i] + ")";
    /* The type error when no candidate fits: the function and what each argument takes */
    std::string who = class_node && cur_kind != CK_GLOBAL ? hsTypeName(Char(class_name)) + "." + hname : hname;
    std::string msg = "'Text \"No overload of " + who + " takes these argument types; it takes:\"";
    for (int i = 0; i < k; ++i) {
      std::string a = "a" + std::to_string(i);
      if (std::find(vars.begin(), vars.end(), a) == vars.end()) continue;
      std::set<std::string> seen;
      std::string acc;
      for (size_t c = 0; c < cands.size(); ++c)
	for (size_t m = 0; m < cands[c]->acc[i].size(); ++m)
	  if (seen.insert(cands[c]->acc[i][m]).second) acc += (acc.empty() ? "" : " | ") + (cands[c]->acc[i][m] == "*" ? std::string("anything") : cands[c]->acc[i][m]);
      msg += " ':$$: 'Text \"  argument " + std::to_string(i + 1 + (member ? 1 : 0)) + ": " + acc + "\"";
    }
    Printf(f_hs_families, "type %s'Sel%s = Pick (%s) (%s)\n", key, vlist.c_str(), msg.c_str(), inter.c_str());
    if (common.empty()) {
      /* One family per output: F<n>'Out, F<n>'Out1, ... */
      std::vector<std::string> rs;
      for (size_t o = 0; o < nouts; ++o) {
	std::string on = std::string(key) + "'Out" + (o ? std::to_string(o) : std::string(""));
	Printf(f_hs_families, "type family %s (n :: Nat) :: Type where\n", on.c_str());
	for (size_t c = 0; c < cands.size(); ++c) Printf(f_hs_families, "  %s %d = %s\n", on.c_str(), (int)c, cands[c]->outs[o].c_str());
	std::string r = on + " (" + key + "'Sel" + vlist + ")";
	constraints.push_back("FromRV (" + r + ")");
	rs.push_back(r);
      }
      result = rs.size() == 1 ? rs[0] : "(";
      if (rs.size() > 1) {
	for (size_t o = 0; o < rs.size(); ++o) result += (o ? ", " : "") + rs[o];
	result += ")";
      }
    } else {
      constraints.push_back(std::string("KnownNat (") + key + "'Sel" + vlist + ")");
    }
    Printf(f_hs_families, "\n");
  } else if (common.empty()) {
    Printf(f_hs_funcs, "-- %s: outputs not determined by the argument types\n\n", def.c_str());
    return;
  }

  /* Type classes: the candidate chosen when every type variable is the member type m, or [m]
     where the position takes lists of it */
  if (cur_kind == CK_GLOBAL && !sels.empty() && vars.size() == sels.size()) {
    for (std::map<std::string, std::vector<std::string> >::iterator f = families.begin(); f != families.end(); ++f) {
      bool ok = !f->second.empty();
      std::vector<bool> listy(posinfo.size(), false);
      for (size_t p = 0; ok && p < posinfo.size(); ++p) {
	const std::string &t0 = f->second[0];
	if (posinfo[p].first.count(t0)) listy[p] = false;
	else if (posinfo[p].first.count("(KList " + t0 + ")")) listy[p] = true;
	else ok = false;
      }
      std::string out_form;
      for (size_t t = 0; ok && t < f->second.size(); ++t) {
	const std::string &tt = f->second[t];
	std::vector<size_t> sel;
	for (size_t p = 0; p < posinfo.size(); ++p) {
	  std::vector<size_t> l = posinfo[p].second;
	  std::map<std::string, std::vector<size_t> >::iterator it = posinfo[p].first.find(listy[p] ? "(KList " + tt + ")" : tt);
	  if (it != posinfo[p].first.end()) l.insert(l.end(), it->second.begin(), it->second.end());
	  std::sort(l.begin(), l.end());
	  if (p == 0) {
	    sel = l;
	  } else {
	    std::vector<size_t> r;
	    for (size_t j = 0; j < sel.size(); ++j) if (std::find(l.begin(), l.end(), sel[j]) != l.end()) r.push_back(sel[j]);
	    sel = r;
	  }
	}
	if (sel.empty()) {
	  ok = false;
	} else if (common.empty()) {
	  std::string o = cands[sel[0]]->outs[0];
	  std::string form = o == tt ? "m" : o == "[" + tt + "]" ? "[m]" : "";
	  ok = !form.empty() && (t == 0 || form == out_form);
	  out_form = form;
	}
      }
      if (ok) {
	std::string ms;
	for (size_t i = 0; i < vars.size(); ++i) ms += listy[i] ? " [m]" : " m";
	if (common.empty()) family_supers[f->first].push_back(std::string(key) + "'Out (" + key + "'Sel" + ms + ") ~ " + out_form);
	family_supers[f->first].push_back(std::string("KnownNat (") + key + "'Sel" + ms + ")");
      }
    }
  }
  if (vars.empty() && class_node && cur_kind != CK_GLOBAL && cur_kind != CK_VAR) {
    GenSig g;
    g.owner = hsTypeName(Char(class_name));
    g.sig = member ? (mut ? "Mutable st m -> " : "m -> ") : "";
    for (size_t i = 0; i < plain_params.size(); ++i) g.sig += plain_params[i] + " -> ";
    g.sig += pure ? paren(common) : (mut ? "ST st " : "IO ") + paren(common);
    def_sigs[def] = g;
  }

  /* The candidate the type families chose is called directly: compile-time and run-time choice agree */
  std::string callee = ename;
  bool direct = !sels.empty() && cands.size() > 1;
  for (size_t c = 0; direct && c < cands.size(); ++c) direct = Getattr(cands[c]->n, "wrap:name") && Getattr(cands[c]->n, "sym:overloaded");
  if (direct) {
    std::string kn = std::string("KnownNat (") + key + "'Sel" + vlist + ")";
    if (std::find(constraints.begin(), constraints.end(), kn) == constraints.end()) constraints.push_back(kn);
    callee = "(pickEntry " + ename + " [";
    for (size_t c = 0; c < cands.size(); ++c) callee += std::string(c ? ", " : "") + "e'" + Char(Getattr(cands[c]->n, "wrap:name"));
    callee += std::string("] (natVal (Proxy :: Proxy (") + key + "'Sel" + vlist + "))) [";
    for (size_t i = 0; i < args.size(); ++i) callee += (i ? ", " : "") + args[i];
    callee += "])";
  }
  std::string sig = def + " :: ";
  size_t sig_start = sig.size();
  if (direct) {
    /* The type variables, for the Proxy in the body */
    std::string fa = "forall";
    if (member && !mut && based.count(hsTypeName(Char(class_name)))) fa += " s";
    if (mut) fa += " st";
    for (size_t i = 0; i < vars.size(); ++i) fa += " " + vars[i];
    sig += fa + ". ";
  }
  if (!constraints.empty()) {
    sig += "(";
    for (size_t i = 0; i < constraints.size(); ++i) sig += (i ? ", " : "") + constraints[i];
    sig += ") => ";
  }
  for (size_t i = 0; i < params.size(); ++i) sig += params[i] + " -> ";
  std::string res = either ? "Either SwigError " + paren(result) : paren(result);
  sig += pure ? paren(res) : (mut ? "ST st " : "IO ") + paren(res);
  full_sigs[def] = sig.substr(sig_start);
  if (!cur_doc.empty()) docs[def] = cur_doc;
  size_t nout = cands[0]->outs.size();
  std::string outk = nout <= 1 ? "out" + std::to_string(nout) : "(\\o -> case o of (";
  if (nout > 1) {
    std::string tup = "(" + std::string(nout - 1, ',') + ")";
    for (size_t i = 0; i < nout; ++i) outk += "o" + std::to_string(i) + " : ";
    outk += "_) -> " + tup;
    for (size_t i = 0; i < nout; ++i) outk += std::string(i ? " <*> " : " <$> ") + "take1 o" + std::to_string(i);
    outk += "; _ -> missingOutput)";
  }
  std::string body = def;
  for (size_t i = 0; i < params.size(); ++i) body += " " + (i < (size_t)member ? std::string(mut ? "(Mutable s)" : "s") : std::string("a") + std::to_string(i - (size_t)member));
  body += std::string(" = ") + (mut ? "unsafeIOToST $ " : "") + (either ? (pure ? "pureTry " : "callTry ") : (pure ? "pureCall " : "callIO ")) + callee + " [";
  for (size_t i = 0; i < args.size(); ++i) body += (i ? ", " : "") + args[i];
  body += "] " + std::to_string(num_returns) + " " + outk;
  Printf(f_hs_funcs, "%s\n%s\n\n", sig.c_str(), body.c_str());
  addExport(hname, def);
}

/* Names an overload group: plain = fewest arguments, With = most, numbered otherwise */
void HASKELL::emitGroup(std::vector<Overload> &ovs, const std::string &base, const std::string &ename, int num_returns, bool member) {
  if (ovs.empty()) return;
  int kmin = ovs[0].req, kmax = ovs[0].nin;
  for (size_t i = 1; i < ovs.size(); ++i) {
    kmin = std::min(kmin, ovs[i].req);
    kmax = std::max(kmax, ovs[i].nin);
  }
  std::map<int, std::string> forms;
  forms[kmin] = base;
  if (kmax != kmin) forms[kmax] = base + "_with";
  /* Every arity some candidate takes gets a form: Haskell has no default arguments (Rust passes None) */
  for (size_t i = 0; i < ovs.size(); ++i)
    for (int k = ovs[i].req; k <= ovs[i].nin; ++k)
      if (!forms.count(k)) forms[k] = base + "_" + std::to_string(k);
  for (size_t i = 0; i < ovs.size(); ++i) {
    bool covered = (ovs[i].req <= kmin && kmin <= ovs[i].nin) || (ovs[i].req <= kmax && kmax <= ovs[i].nin);
    if (!covered && !forms.count(ovs[i].nin)) {
      char buf[16];
      sprintf(buf, "_%d", ovs[i].nin);
      forms[ovs[i].nin] = base + buf;
      String *decl = Swig_name_decl(ovs[i].n);
      Swig_warning(WARN_LANG_OVERLOAD_IGNORED, input_file, line_number, "Haskell: %s wrapped as %s (no plain or With form takes %d arguments).\n", decl, hsIdent(base + buf).c_str(), ovs[i].nin);
      Delete(decl);
    }
  }
  for (std::map<int, std::string>::iterator f = forms.begin(); f != forms.end(); ++f) {
    std::vector<Overload *> cands;
    for (size_t i = 0; i < ovs.size(); ++i)
      if (ovs[i].req <= f->first && f->first <= ovs[i].nin) cands.push_back(&ovs[i]);
    emitForm(hsIdent(f->second), f->first, cands, ename, num_returns, member);
  }
}

void HASKELL::emitTyped(Node *n, const std::string &ename, int num_returns) {
  /* Destructors run from finalizers */
  if (Cmp(Getattr(n, "nodeType"), "destructor") == 0) return;
  cur_doc = haddock(n);
  /* Overloads in the order the C++ dispatcher tries them */
  std::vector<Node *> nodes;
  if (Getattr(n, "sym:overloaded")) {
    /* The dispatcher's order (non-const before a const twin): candidates are tried as C++ would */
    List *ranked = Swig_overload_rank(n, true);
    for (int i = 0; ranked && i < Len(ranked); ++i) nodes.push_back((Node *)Getitem(ranked, i));
  } else {
    nodes.push_back(n);
  }
  std::vector<Overload> ovs;
  for (size_t i = 0; i < nodes.size(); ++i) {
    Overload o;
    if (overloadInfo(nodes[i], o)) {
      ovs.push_back(o);
    } else {
      String *decl = Swig_name_decl(nodes[i]);
      Printf(f_hs_funcs, "-- no Haskell mapping for %s: %s\n", fail_type.c_str(), Char(decl));
      Delete(decl);
    }
  }

  std::string base = cur_name ? Char(cur_name) : "";
  bool member = cur_kind == CK_MEMBER;
  if (cur_kind == CK_CTOR) {
    /* A renamed constructor is a named one, e.g. from_ccs */
    base = Cmp(cur_name, class_name) == 0 ? "new" : Char(cur_name);
  } else if (cur_kind == CK_VAR) {
    std::string iname = Char(Getattr(n, "sym:name"));
    bool setter = iname.size() > 4 && iname.compare(iname.size() - 4, 4, "_set") == 0;
    base = setter ? "set_" + base : base;
    member = !ovs.empty() && ovs[0].nin < (int)(Len(Getattr(n, "wrap:parms")) ? ParmList_len(Getattr(n, "wrap:parms")) : 0);
  }

  /* Constructors: the copy constructor is left out, the default one is def */
  if (cur_kind == CK_CTOR && class_node) {
    std::vector<Overload> rest, defaulted;
    for (size_t i = 0; i < ovs.size(); ++i) {
      ParmList *l = Getattr(ovs[i].n, "wrap:parms");
      SwigType *b = ovs[i].nin == 1 && l ? bareType(Getattr(l, "type")) : 0;
      bool copy = b && classLookup(b) == class_node;
      Delete(b);
      if (copy) {
	copyable.insert(class_node);
	/* A copy constructor that also converts (DM from a Double) stays: the dispatcher sends conversions to it */
	std::set<std::string> self;
	self.insert(hsTypeName(Char(class_name)));
	std::map<Node *, std::vector<std::string> >::iterator d = derived_classes.find(class_node);
	if (d != derived_classes.end()) self.insert(d->second.begin(), d->second.end());
	bool converts = false;
	for (size_t m = 0; m < ovs[i].acc[0].size(); ++m) converts = converts || !self.count(ovs[i].acc[0][m]);
	if (!converts) continue;
      }
      if (ovs[i].req == 0 && base == "new") defaulted.push_back(ovs[i]);
      else rest.push_back(ovs[i]);
    }
    if (rest.empty()) {
      /* Only defaulted constructors: new and newWith take them, e.g. Opti.newWith "conic" */
      rest = defaulted;
    } else if (!defaulted.empty()) {
      std::vector<Overload *> d(1, &defaulted[0]);
      emitForm("def", 0, d, ename, num_returns, false);
    }
    ovs = rest;
  }

  /* List twins: a std::vector<T> parameter where a sibling takes T are named <base>_list */
  std::vector<Overload> plain, twins;
  for (size_t i = 0; i < ovs.size(); ++i) {
    bool twin = false;
    for (size_t p = 0; !twin && p < ovs[i].acc.size(); ++p) {
      const std::vector<std::string> &a = ovs[i].acc[p];
      std::set<std::string> elems;
      bool all_vec = !a.empty();
      for (size_t m = 0; all_vec && m < a.size(); ++m) {
	all_vec = a[m][0] == '[';
	if (all_vec) elems.insert(a[m].substr(1, a[m].size() - 2));
      }
      /* Lists of numbers are values, not repetitions (offsets vs an increment) */
      std::string first = all_vec ? a[0].substr(1, a[0].size() - 2) : "";
      if (!all_vec || plainType(first)) continue;
      for (size_t j = 0; !twin && j < ovs.size(); ++j) {
	if (j == i || ovs[j].acc.size() <= p) continue;
	std::set<std::string> sib(ovs[j].acc[p].begin(), ovs[j].acc[p].end());
	bool same = sib.count(first) > 0;
	for (std::set<std::string>::iterator e = elems.begin(); same && e != elems.end(); ++e) same = sib.count(*e) || (*e)[0] == '[';
	for (size_t q = 0; same && q < p; ++q) same = ovs[j].acc[q] == ovs[i].acc[q];
	twin = same;
      }
    }
    (twin ? twins : plain).push_back(ovs[i]);
  }

  emitGroup(plain, base, ename, num_returns, member);
  emitGroup(twins, base + "_list", ename, num_returns, member);
}

/* ------------------------------------------------------------
 * classHandler(): newtype over the object, its instances and upcasts
 * ------------------------------------------------------------ */

int HASKELL::classHandler(Node *n) {
  String *old_class_name = class_name;
  Node *old_class_node = class_node;
  bool old_has_destructor = class_has_destructor;
  class_name = Getattr(n, "sym:name");
  class_node = n;
  class_has_destructor = false;

  SwigType *t = Copy(Getattr(n, "name"));
  SwigType_add_pointer(t);
  SwigType_remember(t);
  String *mangled = SwigType_manglestr(t);

  Language::classHandler(n);

  std::string hn = hsTypeName(Char(class_name));
  classes.push_back(n);
  if (Swig_directorclass(n)) director_classes.push_back(n);
  if (class_has_destructor)
    object_deleters[Char(mangled)] = "e'delete_" + std::string(Char(class_name));
  Printf(f_hs_classes, "newtype %s = %s (ForeignPtr ())\n\n", hn.c_str(), hn.c_str());
  Printf(f_hs_classes, "{-# NOINLINE t'%s #-}\nt'%s :: Ptr ()\nt'%s = typeQuery \"%s\"\n\n", hn.c_str(), hn.c_str(), hn.c_str(), mangled);
  Printf(f_hs_classes, "instance ToRV %s where\n  withRV (%s fp) = withObject fp t'%s\n\n", hn.c_str(), hn.c_str(), hn.c_str());
  Printf(f_hs_classes, "instance FromRV %s where\n  fromRV v = fmap %s <$> takeObject v t'%s\n\n", hn.c_str(), hn.c_str(), hn.c_str());
  Printf(f_hs_classes, "type instance Kind %s = %s\n\n", hn.c_str(), hn.c_str());
  Printf(f_hs_classes, "instance LitDefault n %s\n\n", hn.c_str());
  if (copyable.count(n))
    Printf(f_hs_classes, "instance Copyable %s where\n  copyIO x = callIO e'new_%s [arg x] 1 out1\n\n", hn.c_str(), Char(class_name));
  Printf(f_hs_classes, "instance ToValue %s where\n  toValue (%s fp) = VObject (Object fp t'%s)\n\n", hn.c_str(), hn.c_str(), hn.c_str());
  Printf(f_hs_classes, "-- | %s and the classes derived from it\nclass ToRV s => Is%s s where\n  -- | The same object as a %s\n  as%s :: s -> %s\n\n", hn.c_str(), hn.c_str(), hn.c_str(), hn.c_str(), hn.c_str());
  Printf(f_hs_classes, "instance Is%s %s where\n  as%s = id\n\n", hn.c_str(), hn.c_str(), hn.c_str());
  /* Upcasts: a derived object is an instance of the class of each ancestor */
  {
    std::vector<Node *> q(1, n);
    std::set<Node *> seen(q.begin(), q.end());
    for (size_t i = 0; i < q.size(); ++i) {
      List *bases = Getattr(q[i], "bases");
      for (int b = 0; bases && b < Len(bases); ++b) {
	Node *base = Getitem(bases, b);
	if (!seen.insert(base).second) continue;
	q.push_back(base);
	if (!Len(Getattr(base, "sym:name")) || GetFlag(base, "feature:ignore")) continue;
	std::string bn = hsTypeName(Char(Getattr(base, "sym:name")));
	Printf(f_hs_classes, "instance Is%s %s where\n  as%s x = upcastObject x t'%s %s\n\n", bn.c_str(), hn.c_str(), bn.c_str(), bn.c_str(), bn.c_str());
      }
    }
  }

  Delete(mangled);
  Delete(t);
  class_name = old_class_name;
  class_node = old_class_node;
  class_has_destructor = old_has_destructor;
  return SWIG_OK;
}

int HASKELL::destructorHandler(Node *n) {
  return Language::destructorHandler(n);
}

extern "C" Language *swig_haskell(void) {
  return new HASKELL();
}
