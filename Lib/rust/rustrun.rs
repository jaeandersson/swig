// -----------------------------------------------------------------------------
// rustrun.rs: Rust side of the -rust runtime (guest values, errors, calls)
// -----------------------------------------------------------------------------

/// Dictionary of values of any type: dict!{"a" => 1.0, "b" => &x}
#[macro_export]
macro_rules! dict {
    () => { $crate::rt::Dict::new() };
    ($($k:expr => $v:expr),+ $(,)?) => {{
        let mut d = $crate::rt::Dict::new();
        $(d.insert($k, $v);)+
        d
    }};
}

#[allow(dead_code)]
pub mod rt {
    use std::collections::{BTreeMap, HashMap};
    use std::ffi::c_void;
    use std::os::raw::{c_char, c_int};

    #[repr(C)]
    pub struct SwigRV {
        _private: [u8; 0],
    }

    pub type WrapFn = unsafe extern "C" fn(c_int, *mut *mut SwigRV, c_int, *mut *mut SwigRV) -> c_int;
    pub type InvokeFn = unsafe extern "C" fn(*mut c_void, c_int, *mut *mut SwigRV) -> *mut SwigRV;
    pub type DropFn = unsafe extern "C" fn(*mut c_void);

    pub const NIL: i32 = 0;
    pub const NUM: i32 = 1;
    pub const STR: i32 = 2;
    pub const LIST: i32 = 3;
    pub const DICT: i32 = 4;
    pub const PTR: i32 = 5;
    pub const FUN: i32 = 6;
    pub const BASE: i32 = 7;
    pub const ERR: i32 = 8;
    pub const BUF: i32 = 9;
    pub const F64: i32 = 0;
    pub const I64: i32 = 1;
    pub const BOOL: i32 = 2;

    swig_ffi! {
        pub fn swig_rv_last_error_code() -> c_int;
        pub fn swig_rv_last_error_msg() -> *const c_char;
        pub fn swig_rv_clear_error();
        pub fn swig_rv_free(v: *mut SwigRV);
        pub fn swig_rv_new_nil() -> *mut SwigRV;
        pub fn swig_rv_new_f64(rows: i64, cols: i64, data: *const f64) -> *mut SwigRV;
        pub fn swig_rv_new_i64(rows: i64, cols: i64, data: *const i64) -> *mut SwigRV;
        pub fn swig_rv_new_bool(rows: i64, cols: i64, data: *const u8) -> *mut SwigRV;
        pub fn swig_rv_new_sparse(rows: i64, cols: i64, colind: *const i64, row: *const i64, data: *const f64) -> *mut SwigRV;
        pub fn swig_rv_new_str(s: *const c_char, n: usize) -> *mut SwigRV;
        pub fn swig_rv_new_base() -> *mut SwigRV;
        pub fn swig_rv_new_err(s: *const c_char, n: usize, cancelled: c_int) -> *mut SwigRV;
        pub fn swig_rv_new_list(n: usize) -> *mut SwigRV;
        pub fn swig_rv_list_set(l: *mut SwigRV, i: usize, item: *mut SwigRV);
        pub fn swig_rv_new_dict() -> *mut SwigRV;
        pub fn swig_rv_dict_push(d: *mut SwigRV, key: *const c_char, n: usize, item: *mut SwigRV);
        pub fn swig_rv_new_ptr(ptr: *mut c_void, ty: *mut c_void, own: c_int) -> *mut SwigRV;
        pub fn swig_rv_new_f64_buffer(p: *mut f64, n: i64) -> *mut SwigRV;
        pub fn swig_rv_new_fun(ctx: *mut c_void, invoke: InvokeFn, drop: DropFn) -> *mut SwigRV;
        pub fn swig_rv_kind(v: *const SwigRV) -> c_int;
        pub fn swig_rv_elem(v: *const SwigRV) -> c_int;
        pub fn swig_rv_rows(v: *const SwigRV) -> i64;
        pub fn swig_rv_cols(v: *const SwigRV) -> i64;
        pub fn swig_rv_is_sparse(v: *const SwigRV) -> c_int;
        pub fn swig_rv_f64_data(v: *const SwigRV) -> *const f64;
        pub fn swig_rv_i64_data(v: *const SwigRV) -> *const i64;
        pub fn swig_rv_nnz(v: *const SwigRV) -> usize;
        pub fn swig_rv_colind(v: *const SwigRV) -> *const i64;
        pub fn swig_rv_row(v: *const SwigRV) -> *const i64;
        pub fn swig_rv_str(v: *const SwigRV, n: *mut usize) -> *const c_char;
        pub fn swig_rv_len(v: *const SwigRV) -> usize;
        pub fn swig_rv_item(v: *const SwigRV, i: usize) -> *mut SwigRV;
        pub fn swig_rv_key(v: *const SwigRV, i: usize, n: *mut usize) -> *const c_char;
        pub fn swig_rv_ptr(v: *const SwigRV) -> *mut c_void;
        pub fn swig_rv_type(v: *const SwigRV) -> *mut c_void;
        pub fn swig_rv_type_name(v: *const SwigRV) -> *const c_char;
        pub fn swig_rv_own(v: *const SwigRV) -> c_int;
        pub fn swig_rv_disown(v: *mut SwigRV);
        pub fn swig_rv_cast_ptr(v: *const SwigRV, ty: *mut c_void) -> *mut c_void;
        pub fn swig_rv_type_query(name: *const c_char) -> *mut c_void;
    }

    /// Error raised by a wrapped call
    #[derive(Debug, Clone)]
    pub struct Error {
        pub code: i32,
        pub message: String,
    }

    impl std::fmt::Display for Error {
        fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
            f.write_str(&self.message)
        }
    }

    impl std::error::Error for Error {}

    fn last_error() -> Error {
        unsafe {
            let code = swig_rv_last_error_code();
            let p = swig_rv_last_error_msg();
            let message = if p.is_null() {
                String::new()
            } else {
                std::ffi::CStr::from_ptr(p).to_string_lossy().into_owned()
            };
            swig_rv_clear_error();
            Error { code, message }
        }
    }

    /// Owned guest value
    pub struct RV(pub *mut SwigRV);

    impl Drop for RV {
        fn drop(&mut self) {
            if !self.0.is_null() {
                unsafe {
                    release_owned(self.0);
                    swig_rv_free(self.0)
                }
            }
        }
    }

    /// Deletes objects a value still owns: nobody took them over
    unsafe fn release_owned(v: *mut SwigRV) {
        match swig_rv_kind(v) {
            PTR if swig_rv_own(v) != 0 => {
                let name = std::ffi::CStr::from_ptr(swig_rv_type_name(v)).to_string_lossy();
                if let Some(del) = super::object_deleter(&name) {
                    let p = swig_rv_ptr(v);
                    swig_rv_disown(v);
                    let _ = call(del, vec![RV::ptr(p, swig_rv_type(v), true)], 1);
                }
            }
            LIST | DICT => {
                for i in 0..swig_rv_len(v) {
                    release_owned(swig_rv_item(v, i));
                }
            }
            _ => {}
        }
    }

    impl RV {
        pub fn into_raw(self) -> *mut SwigRV {
            let p = self.0;
            std::mem::forget(self);
            p
        }
        pub fn kind(&self) -> i32 {
            unsafe { swig_rv_kind(self.0) }
        }
        pub fn nil() -> RV {
            RV(unsafe { swig_rv_new_nil() })
        }
        /// Storage of n f64 lent to C++ (not copied); the caller keeps it alive while C++ uses it
        pub fn f64_buffer(p: *mut f64, n: usize) -> RV {
            RV(unsafe { swig_rv_new_f64_buffer(p, n as i64) })
        }
        pub fn list(items: Vec<RV>) -> RV {
            unsafe {
                let l = swig_rv_new_list(items.len());
                for (i, it) in items.into_iter().enumerate() {
                    swig_rv_list_set(l, i, it.into_raw());
                }
                RV(l)
            }
        }
        pub fn dict<'a, I: IntoIterator<Item = (&'a str, RV)>>(items: I) -> RV {
            unsafe {
                let d = swig_rv_new_dict();
                for (k, v) in items {
                    swig_rv_dict_push(d, k.as_ptr() as *const c_char, k.len(), v.into_raw());
                }
                RV(d)
            }
        }
        pub fn f64_matrix(rows: usize, cols: usize, colmajor: &[f64]) -> RV {
            RV(unsafe { swig_rv_new_f64(rows as i64, cols as i64, colmajor.as_ptr()) })
        }
        pub fn ptr(ptr: *mut c_void, ty: *mut c_void, own: bool) -> RV {
            RV(unsafe { swig_rv_new_ptr(ptr, ty, own as c_int) })
        }
        pub fn type_desc(&self) -> String {
            match self.kind() {
                NIL => "None".into(),
                NUM => format!("number({}x{})", unsafe { swig_rv_rows(self.0) }, unsafe { swig_rv_cols(self.0) }),
                STR => "str".into(),
                LIST => "list".into(),
                DICT => "dict".into(),
                PTR => unsafe { std::ffi::CStr::from_ptr(swig_rv_type_name(self.0)).to_string_lossy().into_owned() },
                _ => "fn".into(),
            }
        }
    }

    /// Borrowed view, e.g. a list item
    #[derive(Clone, Copy)]
    pub struct RVRef(pub *mut SwigRV);

    impl RVRef {
        pub fn kind(&self) -> i32 {
            unsafe { swig_rv_kind(self.0) }
        }
        pub fn len(&self) -> usize {
            unsafe { swig_rv_len(self.0) }
        }
        pub fn item(&self, i: usize) -> RVRef {
            RVRef(unsafe { swig_rv_item(self.0, i) })
        }
        pub fn key(&self, i: usize) -> String {
            unsafe {
                let mut n = 0usize;
                let p = swig_rv_key(self.0, i, &mut n);
                String::from_utf8_lossy(std::slice::from_raw_parts(p as *const u8, n)).into_owned()
            }
        }
    }

    /// Host value to guest value
    pub trait ToRV {
        fn to_rv(&self) -> RV;
        /// Conversion of None::<Self>
        fn none_rv() -> RV
        where
            Self: Sized,
        {
            RV::nil()
        }
        /// Conversion of a slice of Self; numeric types override it with a dense column
        fn slice_to_rv(s: &[Self]) -> RV
        where
            Self: Sized,
        {
            RV::list(s.iter().map(|e| e.to_rv()).collect())
        }
    }

    impl<T: ToRV + ?Sized> ToRV for &T {
        fn to_rv(&self) -> RV {
            (**self).to_rv()
        }
    }

    impl ToRV for f64 {
        fn to_rv(&self) -> RV {
            RV(unsafe { swig_rv_new_f64(1, 1, self) })
        }
        fn slice_to_rv(s: &[f64]) -> RV {
            RV(unsafe { swig_rv_new_f64(s.len() as i64, 1, s.as_ptr()) })
        }
    }

    macro_rules! int_to_rv {
        ($($t:ty),*) => {$(
            impl ToRV for $t {
                fn to_rv(&self) -> RV {
                    let v = *self as i64;
                    RV(unsafe { swig_rv_new_i64(1, 1, &v) })
                }
                fn slice_to_rv(s: &[$t]) -> RV {
                    let v: Vec<i64> = s.iter().map(|&e| e as i64).collect();
                    RV(unsafe { swig_rv_new_i64(v.len() as i64, 1, v.as_ptr()) })
                }
            }
        )*};
    }
    int_to_rv!(i8, i16, i32, i64, isize, u8, u16, u32, u64, usize);

    impl ToRV for bool {
        fn to_rv(&self) -> RV {
            let v = *self as u8;
            RV(unsafe { swig_rv_new_bool(1, 1, &v) })
        }
        fn slice_to_rv(s: &[bool]) -> RV {
            let v: Vec<u8> = s.iter().map(|&e| e as u8).collect();
            RV(unsafe { swig_rv_new_bool(v.len() as i64, 1, v.as_ptr()) })
        }
    }

    impl ToRV for str {
        fn to_rv(&self) -> RV {
            RV(unsafe { swig_rv_new_str(self.as_ptr() as *const c_char, self.len()) })
        }
    }

    impl ToRV for String {
        fn to_rv(&self) -> RV {
            self.as_str().to_rv()
        }
    }

    impl<T: ToRV> ToRV for [T] {
        fn to_rv(&self) -> RV {
            T::slice_to_rv(self)
        }
    }

    impl<T: ToRV> ToRV for Vec<T> {
        fn to_rv(&self) -> RV {
            T::slice_to_rv(self)
        }
    }

    impl<T: ToRV, const N: usize> ToRV for [T; N] {
        fn to_rv(&self) -> RV {
            T::slice_to_rv(self)
        }
    }

    impl<T: ToRV> ToRV for Option<T> {
        fn to_rv(&self) -> RV {
            match self {
                Some(v) => v.to_rv(),
                None => T::none_rv(),
            }
        }
    }

    /// `None` for an argument with a default: the argument is left out
    pub enum Omit {}

    impl ToRV for Omit {
        fn to_rv(&self) -> RV {
            match *self {}
        }
        fn none_rv() -> RV {
            RV(std::ptr::null_mut())
        }
    }

    impl HasKind for Option<Omit> {
        type K = kind::Omit;
    }

    impl<K: AsRef<str>, V: ToRV> ToRV for HashMap<K, V> {
        fn to_rv(&self) -> RV {
            RV::dict(self.iter().map(|(k, v)| (k.as_ref(), v.to_rv())))
        }
    }

    impl<K: AsRef<str>, V: ToRV> ToRV for BTreeMap<K, V> {
        fn to_rv(&self) -> RV {
            RV::dict(self.iter().map(|(k, v)| (k.as_ref(), v.to_rv())))
        }
    }

    /// Guest value to host value; panics on a kind mismatch
    pub trait FromRV: Sized {
        fn from_rv(v: RVRef) -> Option<Self>;
    }

    #[track_caller]
    pub fn take<T: FromRV>(v: RV) -> T {
        let desc = v.type_desc();
        match T::from_rv(RVRef(v.0)) {
            Some(r) => r,
            None => panic!("cannot convert {} to {}", desc, std::any::type_name::<T>()),
        }
    }

    impl FromRV for RV {
        fn from_rv(v: RVRef) -> Option<Self> {
            // Takes over a pointer's ownership only through the generated proxies
            let _ = v;
            None
        }
    }

    fn num_scalar(v: RVRef) -> Option<(i32, f64, i64)> {
        unsafe {
            if swig_rv_kind(v.0) != NUM || swig_rv_rows(v.0) != 1 || swig_rv_cols(v.0) != 1 || swig_rv_is_sparse(v.0) != 0 {
                return None;
            }
            let e = swig_rv_elem(v.0);
            if e == F64 {
                let x = *swig_rv_f64_data(v.0);
                Some((e, x, x as i64))
            } else {
                let x = *swig_rv_i64_data(v.0);
                Some((e, x as f64, x))
            }
        }
    }

    impl FromRV for f64 {
        fn from_rv(v: RVRef) -> Option<Self> {
            match num_scalar(v) {
                Some((e, x, _)) if e != BOOL => Some(x),
                _ => None,
            }
        }
    }

    // Buffers lent by C++ for the duration of a director call (nil: an absent one, empty);
    // director traits take them with the lifetime of the call
    impl<'a> FromRV for &'a [f64] {
        fn from_rv(v: RVRef) -> Option<Self> {
            unsafe {
                match swig_rv_kind(v.0) {
                    NIL => Some(&[]),
                    BUF if !swig_rv_ptr(v.0).is_null() => Some(std::slice::from_raw_parts(swig_rv_ptr(v.0) as *const f64, swig_rv_rows(v.0) as usize)),
                    BUF => Some(&[]),
                    _ => None,
                }
            }
        }
    }

    impl<'a> FromRV for &'a mut [f64] {
        fn from_rv(v: RVRef) -> Option<Self> {
            unsafe {
                match swig_rv_kind(v.0) {
                    NIL => Some(&mut []),
                    BUF if !swig_rv_ptr(v.0).is_null() => Some(std::slice::from_raw_parts_mut(swig_rv_ptr(v.0) as *mut f64, swig_rv_rows(v.0) as usize)),
                    BUF => Some(&mut []),
                    _ => None,
                }
            }
        }
    }

    macro_rules! int_from_rv {
        ($($t:ty),*) => {$(
            impl FromRV for $t {
                fn from_rv(v: RVRef) -> Option<Self> {
                    match num_scalar(v) {
                        Some((I64, _, i)) => <$t>::try_from(i).ok(),
                        _ => None,
                    }
                }
            }
        )*};
    }
    int_from_rv!(i32, i64, isize, u32, u64, usize);

    impl FromRV for bool {
        fn from_rv(v: RVRef) -> Option<Self> {
            match num_scalar(v) {
                Some((BOOL, _, i)) => Some(i != 0),
                _ => None,
            }
        }
    }

    impl FromRV for String {
        fn from_rv(v: RVRef) -> Option<Self> {
            unsafe {
                if swig_rv_kind(v.0) != STR {
                    return None;
                }
                let mut n = 0usize;
                let p = swig_rv_str(v.0, &mut n);
                Some(String::from_utf8_lossy(std::slice::from_raw_parts(p as *const u8, n)).into_owned())
            }
        }
    }

    impl<T: FromRV> FromRV for Vec<T> {
        fn from_rv(v: RVRef) -> Option<Self> {
            unsafe {
                match swig_rv_kind(v.0) {
                    LIST => (0..v.len()).map(|i| T::from_rv(v.item(i))).collect(),
                    NUM if swig_rv_is_sparse(v.0) == 0 && (swig_rv_rows(v.0) == 1 || swig_rv_cols(v.0) == 1) => {
                        // Dense vector of scalars: convert element-wise through 1x1 values
                        let n = (swig_rv_rows(v.0) * swig_rv_cols(v.0)) as usize;
                        let e = swig_rv_elem(v.0);
                        let mut out = Vec::with_capacity(n);
                        for k in 0..n {
                            let item = if e == F64 {
                                RV(swig_rv_new_f64(1, 1, swig_rv_f64_data(v.0).add(k)))
                            } else if e == I64 {
                                RV(swig_rv_new_i64(1, 1, swig_rv_i64_data(v.0).add(k)))
                            } else {
                                let b = (*swig_rv_i64_data(v.0).add(k)) as u8;
                                RV(swig_rv_new_bool(1, 1, &b))
                            };
                            out.push(T::from_rv(RVRef(item.0))?);
                        }
                        Some(out)
                    }
                    _ => None,
                }
            }
        }
    }

    impl<T: FromRV> FromRV for HashMap<String, T> {
        fn from_rv(v: RVRef) -> Option<Self> {
            if v.kind() != DICT {
                return None;
            }
            (0..v.len()).map(|i| Some((v.key(i), T::from_rv(v.item(i))?))).collect()
        }
    }

    impl<T: FromRV> FromRV for BTreeMap<String, T> {
        fn from_rv(v: RVRef) -> Option<Self> {
            if v.kind() != DICT {
                return None;
            }
            (0..v.len()).map(|i| Some((v.key(i), T::from_rv(v.item(i))?))).collect()
        }
    }

    impl<T: FromRV> FromRV for Option<T> {
        fn from_rv(v: RVRef) -> Option<Self> {
            if v.kind() == NIL {
                Some(None)
            } else {
                T::from_rv(v).map(Some)
            }
        }
    }

    impl FromRV for () {
        fn from_rv(v: RVRef) -> Option<Self> {
            if v.kind() == NIL {
                Some(())
            } else {
                None
            }
        }
    }

    /// Dynamically typed value, e.g. a GenericType
    #[derive(Clone, PartialEq)]
    pub enum Value {
        None,
        Bool(bool),
        Int(i64),
        Float(f64),
        /// Numeric matrix with more than one row and column, column-major (rows, cols, data);
        /// a vector is a List
        Matrix(usize, usize, Vec<f64>),
        Str(String),
        List(Vec<Value>),
        Dict(BTreeMap<String, Value>),
        /// Wrapped object
        Object(Object),
    }

    /// Numbers compare by value, as in Python: stats["iter_count"] < 10
    impl PartialOrd for Value {
        fn partial_cmp(&self, o: &Value) -> Option<std::cmp::Ordering> {
            match (self, o) {
                (Value::Str(a), Value::Str(b)) => a.partial_cmp(b),
                _ => self.as_f64()?.partial_cmp(&o.as_f64()?),
            }
        }
    }

    macro_rules! value_cmp {
        ($($t:ty),*) => {$(
            impl PartialEq<$t> for Value {
                fn eq(&self, o: &$t) -> bool {
                    self.as_f64() == Some(*o as f64)
                }
            }
            impl PartialOrd<$t> for Value {
                fn partial_cmp(&self, o: &$t) -> Option<std::cmp::Ordering> {
                    self.as_f64()?.partial_cmp(&(*o as f64))
                }
            }
            impl PartialEq<Value> for $t {
                fn eq(&self, o: &Value) -> bool {
                    o == self
                }
            }
            impl PartialOrd<Value> for $t {
                fn partial_cmp(&self, o: &Value) -> Option<std::cmp::Ordering> {
                    o.partial_cmp(self).map(std::cmp::Ordering::reverse)
                }
            }
        )*};
    }
    value_cmp!(i32, i64, f64);

    /// A wrapped object of any class, shared between clones
    #[derive(Clone)]
    pub struct Object(std::rc::Rc<Handle>);

    impl Object {
        fn from_rv(v: RVRef) -> Object {
            unsafe {
                let own = swig_rv_own(v.0) != 0;
                swig_rv_disown(v.0);
                let name = std::ffi::CStr::from_ptr(swig_rv_type_name(v.0)).to_string_lossy();
                let del = super::object_deleter(&name);
                Object(std::rc::Rc::new(Handle { ptr: swig_rv_ptr(v.0), ty: swig_rv_type(v.0), own, del }))
            }
        }
        /// The SWIG type name, e.g. _p_ns__Foo
        pub fn type_name(&self) -> String {
            let rv = RV::ptr(self.0.ptr, self.0.ty, false);
            unsafe { std::ffi::CStr::from_ptr(swig_rv_type_name(rv.0)).to_string_lossy().into_owned() }
        }
        /// A copy as class T, if the object is one
        pub fn get<T: FromRV + Clone>(&self) -> Option<T> {
            let rv = RV::ptr(self.0.ptr, self.0.ty, false);
            T::from_rv(RVRef(rv.0)).map(|borrowed| borrowed.clone())
        }
    }

    impl std::fmt::Debug for Object {
        fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
            write!(f, "Object({})", self.type_name())
        }
    }

    impl PartialEq for Object {
        fn eq(&self, other: &Object) -> bool {
            self.0.ptr == other.0.ptr
        }
    }

    impl Value {
        /// A copy of a wrapped object as class T
        pub fn as_object<T: FromRV + Clone>(&self) -> Option<T> {
            match self {
                Value::Object(o) => o.get(),
                _ => None,
            }
        }
    }

    impl FromRV for Value {
        fn from_rv(v: RVRef) -> Option<Self> {
            unsafe {
                Some(match v.kind() {
                    NIL => Value::None,
                    NUM => {
                        let (r, c) = (swig_rv_rows(v.0) as usize, swig_rv_cols(v.0) as usize);
                        let e = swig_rv_elem(v.0);
                        if r == 1 && c == 1 && swig_rv_is_sparse(v.0) == 0 {
                            match e {
                                F64 => Value::Float(*swig_rv_f64_data(v.0)),
                                I64 => Value::Int(*swig_rv_i64_data(v.0)),
                                _ => Value::Bool(*swig_rv_i64_data(v.0) != 0),
                            }
                        } else if swig_rv_is_sparse(v.0) == 0 && (r <= 1 || c <= 1) {
                            // A vector of any element type is a list, e.g. std::vector<double>
                            if e == F64 {
                                let d = std::slice::from_raw_parts(swig_rv_f64_data(v.0), r * c);
                                Value::List(d.iter().map(|&x| Value::Float(x)).collect())
                            } else {
                                let d = std::slice::from_raw_parts(swig_rv_i64_data(v.0), r * c);
                                Value::List(d.iter().map(|&x| if e == I64 { Value::Int(x) } else { Value::Bool(x != 0) }).collect())
                            }
                        } else {
                            let nnz = swig_rv_nnz(v.0);
                            let mut d = vec![0.0; r * c];
                            if swig_rv_is_sparse(v.0) != 0 {
                                let ci = std::slice::from_raw_parts(swig_rv_colind(v.0), c + 1);
                                let ri = std::slice::from_raw_parts(swig_rv_row(v.0), nnz);
                                let nz = std::slice::from_raw_parts(swig_rv_f64_data(v.0), nnz);
                                for j in 0..c {
                                    for k in ci[j] as usize..ci[j + 1] as usize {
                                        d[ri[k] as usize + j * r] = nz[k];
                                    }
                                }
                            } else if e == F64 {
                                d.copy_from_slice(std::slice::from_raw_parts(swig_rv_f64_data(v.0), r * c));
                            } else {
                                let s = std::slice::from_raw_parts(swig_rv_i64_data(v.0), r * c);
                                for k in 0..r * c {
                                    d[k] = s[k] as f64;
                                }
                            }
                            Value::Matrix(r, c, d)
                        }
                    }
                    STR => Value::Str(String::from_rv(v)?),
                    LIST => Value::List((0..v.len()).map(|i| Value::from_rv(v.item(i))).collect::<Option<_>>()?),
                    DICT => Value::Dict((0..v.len()).map(|i| Some((v.key(i), Value::from_rv(v.item(i))?))).collect::<Option<_>>()?),
                    PTR => Value::Object(Object::from_rv(v)),
                    _ => return None,
                })
            }
        }
    }

    impl Value {
        pub fn as_str(&self) -> Option<&str> {
            match self {
                Value::Str(s) => Some(s),
                _ => None,
            }
        }
        pub fn as_bool(&self) -> Option<bool> {
            match self {
                Value::Bool(b) => Some(*b),
                Value::Int(i) => Some(*i != 0),
                _ => None,
            }
        }
        pub fn as_i64(&self) -> Option<i64> {
            match self {
                Value::Int(i) => Some(*i),
                Value::Bool(b) => Some(*b as i64),
                Value::Float(x) if x.fract() == 0.0 => Some(*x as i64),
                _ => None,
            }
        }
        pub fn as_f64(&self) -> Option<f64> {
            match self {
                Value::Float(x) => Some(*x),
                Value::Int(i) => Some(*i as f64),
                Value::Bool(b) => Some(*b as i64 as f64),
                Value::Matrix(1, 1, d) => Some(d[0]),
                _ => None,
            }
        }
        pub fn as_list(&self) -> Option<&[Value]> {
            match self {
                Value::List(l) => Some(l),
                _ => None,
            }
        }
        pub fn as_dict(&self) -> Option<&BTreeMap<String, Value>> {
            match self {
                Value::Dict(d) => Some(d),
                _ => None,
            }
        }
        fn fmt_nested(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
            match self {
                Value::Str(s) => write!(f, "{:?}", s),
                v => write!(f, "{}", v),
            }
        }
    }

    /// As Python's repr: strings quoted
    impl std::fmt::Debug for Value {
        fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
            self.fmt_nested(f)
        }
    }

    /// Strings print bare at the top level and quoted inside lists and dicts
    impl std::fmt::Display for Value {
        fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
            match self {
                Value::None => write!(f, "None"),
                Value::Bool(b) => write!(f, "{}", b),
                Value::Int(i) => write!(f, "{}", i),
                // 2.0, not 2: a Float does not print as an Int
                Value::Float(x) => write!(f, "{:?}", x),
                Value::Str(s) => write!(f, "{}", s),
                Value::Object(o) => write!(f, "<{}>", o.type_name()),
                Value::Matrix(r, c, d) => {
                    write!(f, "[")?;
                    for i in 0..*r {
                        write!(f, "{}[", if i > 0 { ", " } else { "" })?;
                        for j in 0..*c {
                            write!(f, "{}{}", if j > 0 { ", " } else { "" }, d[i + j * r])?;
                        }
                        write!(f, "]")?;
                    }
                    write!(f, "]")
                }
                Value::List(l) => {
                    write!(f, "[")?;
                    for (i, e) in l.iter().enumerate() {
                        write!(f, "{}", if i > 0 { ", " } else { "" })?;
                        e.fmt_nested(f)?;
                    }
                    write!(f, "]")
                }
                Value::Dict(d) => {
                    write!(f, "{{")?;
                    for (i, (k, e)) in d.iter().enumerate() {
                        write!(f, "{}{:?}: ", if i > 0 { ", " } else { "" }, k)?;
                        e.fmt_nested(f)?;
                    }
                    write!(f, "}}")
                }
            }
        }
    }

    impl ToRV for Value {
        fn to_rv(&self) -> RV {
            match self {
                Value::None => RV::nil(),
                Value::Bool(b) => b.to_rv(),
                Value::Int(i) => i.to_rv(),
                Value::Float(x) => x.to_rv(),
                Value::Matrix(r, c, d) => RV::f64_matrix(*r, *c, d),
                Value::Str(s) => s.to_rv(),
                Value::List(l) => RV::list(l.iter().map(|e| e.to_rv()).collect()),
                Value::Dict(d) => RV::dict(d.iter().map(|(k, v)| (k.as_str(), v.to_rv()))),
                Value::Object(o) => RV::ptr(o.0.ptr, o.0.ty, false),
            }
        }
    }

    // Values from host values, e.g. `"text".into()`, `3.into()`, `vec![1.0, 2.0].into()`
    impl From<bool> for Value {
        fn from(b: bool) -> Value {
            Value::Bool(b)
        }
    }

    macro_rules! value_from_int {
        ($($t:ty),*) => {$(
            impl From<$t> for Value {
                fn from(i: $t) -> Value {
                    Value::Int(i as i64)
                }
            }
        )*};
    }
    value_from_int!(i8, i16, i32, i64, isize, u8, u16, u32, u64, usize);

    impl From<f64> for Value {
        fn from(x: f64) -> Value {
            Value::Float(x)
        }
    }

    impl From<&str> for Value {
        fn from(s: &str) -> Value {
            Value::Str(s.to_string())
        }
    }

    impl From<String> for Value {
        fn from(s: String) -> Value {
            Value::Str(s)
        }
    }

    impl<T: Into<Value>> From<Vec<T>> for Value {
        fn from(l: Vec<T>) -> Value {
            Value::List(l.into_iter().map(Into::into).collect())
        }
    }

    impl From<BTreeMap<String, Value>> for Value {
        fn from(d: BTreeMap<String, Value>) -> Value {
            Value::Dict(d)
        }
    }

    /// Kinds of argument values: overloads are resolved on these at compile time
    pub mod kind {
        use std::marker::PhantomData;
        pub struct Omit;
        pub struct F64;
        pub struct I64;
        pub struct Bool;
        pub struct Str;
        pub struct Dict;
        pub struct Vec<K>(PhantomData<K>);
        pub struct Map<K>(PhantomData<K>);
        pub struct Pair<A, B>(PhantomData<(A, B)>);
    }

    /// Value with a kind
    pub trait HasKind {
        type K;
    }

    impl<T: HasKind + ?Sized> HasKind for &T {
        type K = T::K;
    }

    impl<T: HasKind + ?Sized> HasKind for &mut T {
        type K = T::K;
    }

    macro_rules! has_kind {
        ($k:ident: $($t:ty),*) => {$(
            impl HasKind for $t {
                type K = kind::$k;
            }
        )*};
    }
    has_kind!(F64: f64);
    has_kind!(I64: i8, i16, i32, i64, isize, u8, u16, u32, u64, usize);
    has_kind!(Bool: bool);
    has_kind!(Str: str, String);

    impl<X: HasKind> HasKind for Vec<X> {
        type K = kind::Vec<X::K>;
    }

    impl<X: HasKind> HasKind for [X] {
        type K = kind::Vec<X::K>;
    }

    impl<X: HasKind, const N: usize> HasKind for [X; N] {
        type K = kind::Vec<X::K>;
    }

    impl<S: AsRef<str>, X: HasKind> HasKind for HashMap<S, X> {
        type K = kind::Map<X::K>;
    }

    impl<S: AsRef<str>, X: HasKind> HasKind for BTreeMap<S, X> {
        type K = kind::Map<X::K>;
    }

    impl<A: HasKind, B: HasKind> HasKind for (A, B) {
        type K = kind::Pair<A::K, B::K>;
    }


    impl<A: ToRV, B: ToRV> ToRV for (A, B) {
        fn to_rv(&self) -> RV {
            RV::list(vec![self.0.to_rv(), self.1.to_rv()])
        }
    }

    impl<A: FromRV, B: FromRV> FromRV for (A, B) {
        fn from_rv(v: RVRef) -> Option<Self> {
            if v.kind() != LIST || v.len() != 2 {
                return None;
            }
            Some((A::from_rv(v.item(0))?, B::from_rv(v.item(1))?))
        }
    }

    /// Set of overload candidates, bit c for candidate c
    pub struct Mask<const B: u64>;

    /// Candidates accepting both
    pub trait Join<M> {
        type Out;
    }

    /// Dictionary with values of any type, see the dict! macro
    /// Values a Dict takes; it keeps them (moved, or copied from a reference), so it borrows nothing
    pub trait DictValue {
        fn into_boxed(self) -> Box<dyn ToRV>;
    }

    /// Values a Dict copies when given a reference
    pub trait DictRef {
        fn boxed(&self) -> Box<dyn ToRV>;
    }

    impl<T: DictRef + ?Sized> DictValue for &T {
        fn into_boxed(self) -> Box<dyn ToRV> {
            self.boxed()
        }
    }

    impl<T: DictRef + ?Sized> DictValue for &mut T {
        fn into_boxed(self) -> Box<dyn ToRV> {
            self.boxed()
        }
    }

    impl<T: DictRef + ?Sized> DictRef for &T {
        fn boxed(&self) -> Box<dyn ToRV> {
            (**self).boxed()
        }
    }

    impl<T: ToRV + ?Sized> ToRV for Box<T> {
        fn to_rv(&self) -> RV {
            (**self).to_rv()
        }
    }

    macro_rules! dict_value_clone {
        ($($t:ty),*) => {$(
            impl DictValue for $t {
                fn into_boxed(self) -> Box<dyn ToRV> {
                    Box::new(self)
                }
            }
            impl DictRef for $t {
                fn boxed(&self) -> Box<dyn ToRV> {
                    Box::new(self.clone())
                }
            }
        )*};
    }
    dict_value_clone!(f64, i8, i16, i32, i64, isize, u8, u16, u32, u64, usize, bool, String, Value);

    impl DictRef for str {
        fn boxed(&self) -> Box<dyn ToRV> {
            Box::new(self.to_string())
        }
    }

    impl<T: DictRef> DictRef for [T] {
        fn boxed(&self) -> Box<dyn ToRV> {
            Box::new(self.iter().map(|v| v.boxed()).collect::<Vec<_>>())
        }
    }

    impl<T: DictRef> DictRef for Vec<T> {
        fn boxed(&self) -> Box<dyn ToRV> {
            self.as_slice().boxed()
        }
    }

    impl<T: DictValue> DictValue for Vec<T> {
        fn into_boxed(self) -> Box<dyn ToRV> {
            Box::new(self.into_iter().map(|v| v.into_boxed()).collect::<Vec<_>>())
        }
    }

    impl<T: DictRef, const N: usize> DictRef for [T; N] {
        fn boxed(&self) -> Box<dyn ToRV> {
            self.as_slice().boxed()
        }
    }

    impl<T: DictValue, const N: usize> DictValue for [T; N] {
        fn into_boxed(self) -> Box<dyn ToRV> {
            Box::new(self.into_iter().map(|v| v.into_boxed()).collect::<Vec<_>>())
        }
    }

    impl<T: DictValue> DictValue for Option<T> {
        fn into_boxed(self) -> Box<dyn ToRV> {
            match self {
                Some(v) => v.into_boxed(),
                None => Box::new(Value::None),
            }
        }
    }

    impl<K: AsRef<str>, V: DictValue> DictValue for HashMap<K, V> {
        fn into_boxed(self) -> Box<dyn ToRV> {
            Box::new(Dict(self.into_iter().map(|(k, v)| (k.as_ref().to_string(), std::rc::Rc::from(v.into_boxed()))).collect()))
        }
    }

    impl<K: AsRef<str>, V: DictRef> DictRef for HashMap<K, V> {
        fn boxed(&self) -> Box<dyn ToRV> {
            Box::new(Dict(self.iter().map(|(k, v)| (k.as_ref().to_string(), std::rc::Rc::from(v.boxed()))).collect()))
        }
    }

    impl<K: AsRef<str>, V: DictValue> DictValue for BTreeMap<K, V> {
        fn into_boxed(self) -> Box<dyn ToRV> {
            Box::new(Dict(self.into_iter().map(|(k, v)| (k.as_ref().to_string(), std::rc::Rc::from(v.into_boxed()))).collect()))
        }
    }

    impl<K: AsRef<str>, V: DictRef> DictRef for BTreeMap<K, V> {
        fn boxed(&self) -> Box<dyn ToRV> {
            Box::new(Dict(self.iter().map(|(k, v)| (k.as_ref().to_string(), std::rc::Rc::from(v.boxed()))).collect()))
        }
    }

    impl<A: DictValue, B: DictValue> DictValue for (A, B) {
        fn into_boxed(self) -> Box<dyn ToRV> {
            Box::new((self.0.into_boxed(), self.1.into_boxed()))
        }
    }

    /// Dictionary of values of any type, e.g. options; built with dict!
    #[derive(Clone)]
    pub struct Dict(pub Vec<(String, std::rc::Rc<dyn ToRV>)>);

    impl Dict {
        pub fn new() -> Self {
            Dict(Vec::new())
        }
        /// Sets key, replacing an earlier value
        pub fn insert(&mut self, key: &str, value: impl DictValue) {
            let v = std::rc::Rc::from(value.into_boxed());
            match self.0.iter_mut().find(|(k, _)| k == key) {
                Some(e) => e.1 = v,
                None => self.0.push((key.to_string(), v)),
            }
        }
    }

    impl Default for Dict {
        fn default() -> Self {
            Dict::new()
        }
    }

    impl DictValue for Dict {
        fn into_boxed(self) -> Box<dyn ToRV> {
            Box::new(self)
        }
    }

    impl ToRV for Dict {
        fn to_rv(&self) -> RV {
            RV::dict(self.0.iter().map(|(k, v)| (k.as_str(), v.to_rv())))
        }
    }

    impl HasKind for Dict {
        type K = kind::Dict;
    }

    impl<S: AsRef<str>> HasKind for HashMap<S, Value> {
        type K = kind::Dict;
    }

    impl<S: AsRef<str>> HasKind for BTreeMap<S, Value> {
        type K = kind::Dict;
    }

    /// The first output
    #[track_caller]
    pub fn out1<T: FromRV>(o: Vec<RV>) -> T {
        take(o.into_iter().next().expect("missing output"))
    }

    /// Wrapped C++ object; deletes it on drop when owned
    pub struct Handle {
        pub ptr: *mut c_void,
        pub ty: *mut c_void,
        pub own: bool,
        pub del: Option<WrapFn>,
    }

    impl Handle {
        pub fn to_rv(&self) -> RV {
            RV::ptr(self.ptr, self.ty, false)
        }
        /// Take over the pointer held by v, converting it to type ty
        pub fn from_rv(v: RVRef, ty: *mut c_void, del: Option<WrapFn>) -> Option<Handle> {
            unsafe {
                if swig_rv_kind(v.0) != PTR {
                    return None;
                }
                let p = swig_rv_cast_ptr(v.0, ty);
                if p.is_null() {
                    return None;
                }
                let own = swig_rv_own(v.0) != 0;
                swig_rv_disown(v.0);
                Some(Handle { ptr: p, ty, own, del })
            }
        }
    }

    impl Drop for Handle {
        fn drop(&mut self) {
            if self.own {
                if let Some(del) = self.del {
                    let _ = call(del, vec![RV::ptr(self.ptr, self.ty, true)], 1);
                }
            }
        }
    }

    /// Run the module initialization once
    pub fn init() {
        static ONCE: std::sync::Once = std::sync::Once::new();
        ONCE.call_once(|| unsafe { super::ffi::swig_rust_init() });
    }

    pub fn type_query(name: &str) -> *mut c_void {
        init();
        let c = std::ffi::CString::new(name).unwrap();
        let t = unsafe { swig_rv_type_query(c.as_ptr()) };
        assert!(!t.is_null(), "unknown SWIG type {}", name);
        t
    }

    /// Call a wrapper with converted arguments; returns all outputs
    #[track_caller]
    pub fn call(f: WrapFn, args: Vec<RV>, nout: usize) -> Result<Vec<RV>, Error> {
        init();
        // Omitted (defaulted) arguments are trailing
        let mut argv: Vec<*mut SwigRV> = args.into_iter().map(|a| a.into_raw()).collect();
        if let Some(n) = argv.iter().position(|a| a.is_null()) {
            if argv[n..].iter().any(|a| !a.is_null()) {
                for a in argv {
                    unsafe { swig_rv_free(a) };
                }
                panic!("an argument after a None (default) argument must be None too");
            }
            argv.truncate(n);
        }
        let mut resv: Vec<*mut SwigRV> = vec![std::ptr::null_mut(); nout.max(1)];
        let flag = unsafe {
            swig_rv_clear_error();
            f(resv.len() as c_int, resv.as_mut_ptr(), argv.len() as c_int, argv.as_mut_ptr())
        };
        for a in argv {
            unsafe {
                release_owned(a);
                swig_rv_free(a)
            };
        }
        let out: Vec<RV> = resv.into_iter().filter(|p| !p.is_null()).map(RV).collect();
        if flag != 0 {
            return Err(last_error());
        }
        Ok(out)
    }

    /// As call, but panics on error
    #[track_caller]
    pub fn call_or_panic(f: WrapFn, args: Vec<RV>, nout: usize) -> Vec<RV> {
        match call(f, args, nout) {
            Ok(r) => r,
            Err(e) => panic!("{}", e),
        }
    }

    impl ToRV for () {
        fn to_rv(&self) -> RV {
            RV::nil()
        }
    }

    /// Payload of director_base
    pub struct Base;

    /// Default body of director trait methods: the C++ implementation runs instead
    pub fn director_base() -> ! {
        std::panic::resume_unwind(Box::new(Base))
    }

    /// Argument i of a director upcall
    pub fn director_arg<T: FromRV>(a: &[RVRef], i: usize) -> T {
        match T::from_rv(a[i]) {
            Some(x) => x,
            None => panic!("director argument {}: cannot convert to {}", i, std::any::type_name::<T>()),
        }
    }

    /// Dispatches an upcall by method name
    pub type DirectorFn = dyn Fn(&str, &[RVRef]) -> Box<dyn ToRV> + Send + Sync;

    thread_local! {
        // Results of upcalls in progress on this thread, alive until C++ has converted them
        static DIRECTOR_KEEP: std::cell::RefCell<Vec<Option<Box<dyn ToRV>>>> = std::cell::RefCell::new(Vec::new());
    }

    unsafe extern "C" fn director_invoke(ctx: *mut c_void, argc: c_int, argv: *mut *mut SwigRV) -> *mut SwigRV {
        if argc == 0 {
            DIRECTOR_KEEP.with(|k| k.borrow_mut().pop());
            return std::ptr::null_mut();
        }
        let f = &*(ctx as *const Box<DirectorFn>);
        let argv = std::slice::from_raw_parts(argv, argc as usize);
        let method = String::from_rv(RVRef(argv[0])).unwrap_or_default();
        let args: Vec<RVRef> = argv[1..].iter().map(|&p| RVRef(p)).collect();
        match std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| f(&method, &args))) {
            Ok(r) => {
                let rv = r.to_rv().into_raw();
                DIRECTOR_KEEP.with(|k| k.borrow_mut().push(Some(r)));
                rv
            }
            Err(p) => {
                DIRECTOR_KEEP.with(|k| k.borrow_mut().push(None));
                if p.is::<Base>() {
                    return swig_rv_new_base();
                }
                let msg = if let Some(s) = p.downcast_ref::<&str>() {
                    s.to_string()
                } else if let Some(s) = p.downcast_ref::<String>() {
                    s.clone()
                } else {
                    "panic".to_string()
                };
                let msg = format!("Rust {}() panicked: {}", method, msg);
                swig_rv_new_err(msg.as_ptr() as *const c_char, msg.len(), 0)
            }
        }
    }

    unsafe extern "C" fn director_drop(ctx: *mut c_void) {
        drop(Box::from_raw(ctx as *mut Box<DirectorFn>));
    }

    // The C++ object (pointer, type) of each director implementation, by the implementation's address
    static DIRECTOR_SELF: std::sync::Mutex<Option<HashMap<usize, (usize, usize)>>> = std::sync::Mutex::new(None);

    /// Registration of a director implementation; dropped with it
    pub struct DirectorSelf(usize);

    impl DirectorSelf {
        pub fn new(imp: *const c_void) -> DirectorSelf {
            DirectorSelf(imp as usize)
        }
        /// Records the C++ object that owns the implementation
        pub fn set(imp: *const c_void, h: &Handle) {
            DIRECTOR_SELF.lock().unwrap().get_or_insert_with(HashMap::new).insert(imp as usize, (h.ptr as usize, h.ty as usize));
        }
    }

    impl Drop for DirectorSelf {
        fn drop(&mut self) {
            if let Some(m) = DIRECTOR_SELF.lock().unwrap().as_mut() {
                m.remove(&self.0);
            }
        }
    }

    /// A non-owning handle to the C++ object of a director implementation, for as long as it is borrowed
    #[track_caller]
    pub fn director_self(imp: *const c_void) -> Handle {
        let e = DIRECTOR_SELF.lock().unwrap().as_ref().and_then(|m| m.get(&(imp as usize)).copied());
        let (ptr, ty) = e.expect("base(): not an implementation registered through from_impl");
        Handle { ptr: ptr as *mut c_void, ty: ty as *mut c_void, own: false, del: None }
    }

    /// A value borrowed for 'a
    pub struct Borrowed<'a, T>(T, std::marker::PhantomData<&'a ()>);

    impl<'a, T> Borrowed<'a, T> {
        pub fn new(x: T) -> Self {
            Borrowed(x, std::marker::PhantomData)
        }
    }

    impl<'a, T> std::ops::Deref for Borrowed<'a, T> {
        type Target = T;
        fn deref(&self) -> &T {
            &self.0
        }
    }

    /// The closure a director object calls for its virtual methods
    pub fn director_fn(f: Box<DirectorFn>) -> RV {
        RV(unsafe { swig_rv_new_fun(Box::into_raw(Box::new(f)) as *mut c_void, director_invoke, director_drop) })
    }
}
