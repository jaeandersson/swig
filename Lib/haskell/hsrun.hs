-- hsrun.hs: Haskell side of the -haskell runtime (guest values, errors, calls)

import Foreign
import Foreign.C
import qualified Foreign.Concurrent as FC
import System.IO.Unsafe (unsafePerformIO)
import Control.Exception (Exception, SomeException, AsyncException, throw, throwIO, evaluate, finally, try, fromException, displayException)
import Control.Monad.ST (ST, runST)
import Control.Monad.ST.Unsafe (unsafeIOToST)
import Control.Monad (forM, forM_, unless, when, zipWithM_)
import Data.IORef
import Data.Coerce (coerce)
import GHC.Float (float2Double)
import Data.Kind (Type)
import Data.Proxy (Proxy (..))
import Data.Map.Strict (Map)
import qualified Data.Map.Strict as Map
import Data.Type.Bool (If)
import GHC.TypeLits hiding (TypeError)
import qualified GHC.TypeLits
import qualified GHC.Foreign as GF
import qualified Numeric
import GHC.IO.Encoding (utf8)
import System.Environment (lookupEnv)
import System.IO (hFlush, stdout)
import System.Posix.DynamicLinker (DL, RTLDFlags (..), dlopen, dlsym)

-- | A guest value owned by the wrapper library
data SwigRV

type RVP = Ptr SwigRV

-- | An exported wrapper: int f(int resc, SwigRV **resv, int argc, SwigRV **argv)
type Entry = FunPtr (CInt -> Ptr RVP -> CInt -> Ptr RVP -> IO CInt)

-- | Kinds of errors, as SWIG classifies them
data SwigErrorKind
  = MemoryError
  | IOError
  | RuntimeError
  | IndexError
  | TypeError
  | DivisionByZero
  | OverflowError
  | SyntaxError
  | ValueError
  | SystemError
  | AttributeError
  | UnknownError
  deriving (Eq, Show)

-- | Error raised by a wrapped call: its kind and the full C++ message
data SwigError = SwigError
  { swigErrorKind :: !SwigErrorKind
  , swigErrorMessage :: !String
  }

instance Show SwigError where
  show e = show (swigErrorKind e) ++ ": " ++ swigErrorMessage e

instance Exception SwigError

swigErrorKindOf :: Int -> SwigErrorKind
swigErrorKindOf c = case c of
  -12 -> MemoryError
  -2 -> IOError
  -3 -> RuntimeError
  -4 -> IndexError
  -5 -> TypeError
  -6 -> DivisionByZero
  -7 -> OverflowError
  -8 -> SyntaxError
  -9 -> ValueError
  -10 -> SystemError
  -11 -> AttributeError
  _ -> UnknownError

-- | The Right value, or the error of a Left thrown in IO
orThrow :: Either SwigError a -> IO a
orThrow = either throwIO return

swigThrow :: Int -> String -> IO a
swigThrow c m = throwIO (SwigError (swigErrorKindOf c) m)

-- Wrapper library, opened on first use: $<MODULE>_HASKELL_LIB, else the default name
{-# NOINLINE swigLib #-}
swigLib :: DL
swigLib = unsafePerformIO $ do
  env <- lookupEnv swigLibEnv
  dlopen (maybe swigLibFile id env) [RTLD_NOW, RTLD_GLOBAL]

swigSym :: String -> FunPtr a
swigSym name = unsafePerformIO (castFunPtr <$> dlsym swigLib name)

-- | A wrapper entry by symbol name, resolved on first use
entry :: String -> Entry
entry = swigSym

{-# NOINLINE swigInit #-}
swigInit :: ()
swigInit = unsafePerformIO (mkVoid (swigSym swigInitName))

-- The swig_rv_* API
foreign import ccall unsafe "dynamic" mkVoid :: FunPtr (IO ()) -> IO ()
foreign import ccall unsafe "dynamic" mkNew0 :: FunPtr (IO RVP) -> IO RVP
foreign import ccall unsafe "dynamic" mkNewF64 :: FunPtr (CLLong -> CLLong -> Ptr CDouble -> IO RVP) -> CLLong -> CLLong -> Ptr CDouble -> IO RVP
foreign import ccall unsafe "dynamic" mkNewI64 :: FunPtr (CLLong -> CLLong -> Ptr CLLong -> IO RVP) -> CLLong -> CLLong -> Ptr CLLong -> IO RVP
foreign import ccall unsafe "dynamic" mkNewBool :: FunPtr (CLLong -> CLLong -> Ptr CUChar -> IO RVP) -> CLLong -> CLLong -> Ptr CUChar -> IO RVP
foreign import ccall unsafe "dynamic" mkNewStr :: FunPtr (CString -> CSize -> IO RVP) -> CString -> CSize -> IO RVP
foreign import ccall unsafe "dynamic" mkNewN :: FunPtr (CSize -> IO RVP) -> CSize -> IO RVP
foreign import ccall unsafe "dynamic" mkListSet :: FunPtr (RVP -> CSize -> RVP -> IO ()) -> RVP -> CSize -> RVP -> IO ()
foreign import ccall unsafe "dynamic" mkDictPush :: FunPtr (RVP -> CString -> CSize -> RVP -> IO ()) -> RVP -> CString -> CSize -> RVP -> IO ()
foreign import ccall unsafe "dynamic" mkNewPtr :: FunPtr (Ptr () -> Ptr () -> CInt -> IO RVP) -> Ptr () -> Ptr () -> CInt -> IO RVP
foreign import ccall unsafe "dynamic" mkInt :: FunPtr (RVP -> IO CInt) -> RVP -> IO CInt
foreign import ccall unsafe "dynamic" mkLL :: FunPtr (RVP -> IO CLLong) -> RVP -> IO CLLong
foreign import ccall unsafe "dynamic" mkSize :: FunPtr (RVP -> IO CSize) -> RVP -> IO CSize
foreign import ccall unsafe "dynamic" mkF64Data :: FunPtr (RVP -> IO (Ptr CDouble)) -> RVP -> IO (Ptr CDouble)
foreign import ccall unsafe "dynamic" mkI64Data :: FunPtr (RVP -> IO (Ptr CLLong)) -> RVP -> IO (Ptr CLLong)
foreign import ccall unsafe "dynamic" mkStr :: FunPtr (RVP -> Ptr CSize -> IO CString) -> RVP -> Ptr CSize -> IO CString
foreign import ccall unsafe "dynamic" mkItem :: FunPtr (RVP -> CSize -> IO RVP) -> RVP -> CSize -> IO RVP
foreign import ccall unsafe "dynamic" mkKey :: FunPtr (RVP -> CSize -> Ptr CSize -> IO CString) -> RVP -> CSize -> Ptr CSize -> IO CString
foreign import ccall unsafe "dynamic" mkPtr :: FunPtr (RVP -> IO (Ptr ())) -> RVP -> IO (Ptr ())
foreign import ccall unsafe "dynamic" mkTypeName :: FunPtr (RVP -> IO CString) -> RVP -> IO CString
foreign import ccall unsafe "dynamic" mkUnit :: FunPtr (RVP -> IO ()) -> RVP -> IO ()
foreign import ccall unsafe "dynamic" mkCast :: FunPtr (RVP -> Ptr () -> IO (Ptr ())) -> RVP -> Ptr () -> IO (Ptr ())
foreign import ccall unsafe "dynamic" mkQuery :: FunPtr (CString -> IO (Ptr ())) -> CString -> IO (Ptr ())
-- Wrapped calls are safe: C++ may call back into Haskell
foreign import ccall safe "dynamic" mkInvoke
  :: FunPtr (Entry -> CInt -> Ptr RVP -> CInt -> Ptr RVP -> Ptr RVP -> IO CInt)
  -> Entry -> CInt -> Ptr RVP -> CInt -> Ptr RVP -> Ptr RVP -> IO CInt

{-# NOINLINE p_new_nil #-}
p_new_nil :: FunPtr (IO RVP)
p_new_nil = swigSym "swig_rv_new_nil"
{-# NOINLINE p_new_f64 #-}
p_new_f64 :: FunPtr (CLLong -> CLLong -> Ptr CDouble -> IO RVP)
p_new_f64 = swigSym "swig_rv_new_f64"
{-# NOINLINE p_new_i64 #-}
p_new_i64 :: FunPtr (CLLong -> CLLong -> Ptr CLLong -> IO RVP)
p_new_i64 = swigSym "swig_rv_new_i64"
{-# NOINLINE p_new_bool #-}
p_new_bool :: FunPtr (CLLong -> CLLong -> Ptr CUChar -> IO RVP)
p_new_bool = swigSym "swig_rv_new_bool"
{-# NOINLINE p_new_str #-}
p_new_str :: FunPtr (CString -> CSize -> IO RVP)
p_new_str = swigSym "swig_rv_new_str"
{-# NOINLINE p_new_list #-}
p_new_list :: FunPtr (CSize -> IO RVP)
p_new_list = swigSym "swig_rv_new_list"
{-# NOINLINE p_list_set #-}
p_list_set :: FunPtr (RVP -> CSize -> RVP -> IO ())
p_list_set = swigSym "swig_rv_list_set"
{-# NOINLINE p_new_dict #-}
p_new_dict :: FunPtr (IO RVP)
p_new_dict = swigSym "swig_rv_new_dict"
{-# NOINLINE p_dict_push #-}
p_dict_push :: FunPtr (RVP -> CString -> CSize -> RVP -> IO ())
p_dict_push = swigSym "swig_rv_dict_push"
{-# NOINLINE p_new_ptr #-}
p_new_ptr :: FunPtr (Ptr () -> Ptr () -> CInt -> IO RVP)
p_new_ptr = swigSym "swig_rv_new_ptr"
{-# NOINLINE p_kind #-}
p_kind :: FunPtr (RVP -> IO CInt)
p_kind = swigSym "swig_rv_kind"
{-# NOINLINE p_elem #-}
p_elem :: FunPtr (RVP -> IO CInt)
p_elem = swigSym "swig_rv_elem"
{-# NOINLINE p_rows #-}
p_rows :: FunPtr (RVP -> IO CLLong)
p_rows = swigSym "swig_rv_rows"
{-# NOINLINE p_cols #-}
p_cols :: FunPtr (RVP -> IO CLLong)
p_cols = swigSym "swig_rv_cols"
{-# NOINLINE p_is_sparse #-}
p_is_sparse :: FunPtr (RVP -> IO CInt)
p_is_sparse = swigSym "swig_rv_is_sparse"
{-# NOINLINE p_is_seq #-}
p_is_seq :: FunPtr (RVP -> IO CInt)
p_is_seq = swigSym "swig_rv_is_seq"
{-# NOINLINE p_f64_data #-}
p_f64_data :: FunPtr (RVP -> IO (Ptr CDouble))
p_f64_data = swigSym "swig_rv_f64_data"
{-# NOINLINE p_i64_data #-}
p_i64_data :: FunPtr (RVP -> IO (Ptr CLLong))
p_i64_data = swigSym "swig_rv_i64_data"
{-# NOINLINE p_nnz #-}
p_nnz :: FunPtr (RVP -> IO CSize)
p_nnz = swigSym "swig_rv_nnz"
{-# NOINLINE p_colind #-}
p_colind :: FunPtr (RVP -> IO (Ptr CLLong))
p_colind = swigSym "swig_rv_colind"
{-# NOINLINE p_row #-}
p_row :: FunPtr (RVP -> IO (Ptr CLLong))
p_row = swigSym "swig_rv_row"
{-# NOINLINE p_str #-}
p_str :: FunPtr (RVP -> Ptr CSize -> IO CString)
p_str = swigSym "swig_rv_str"
{-# NOINLINE p_len #-}
p_len :: FunPtr (RVP -> IO CSize)
p_len = swigSym "swig_rv_len"
{-# NOINLINE p_item #-}
p_item :: FunPtr (RVP -> CSize -> IO RVP)
p_item = swigSym "swig_rv_item"
{-# NOINLINE p_key #-}
p_key :: FunPtr (RVP -> CSize -> Ptr CSize -> IO CString)
p_key = swigSym "swig_rv_key"
{-# NOINLINE p_ptr #-}
p_ptr :: FunPtr (RVP -> IO (Ptr ()))
p_ptr = swigSym "swig_rv_ptr"
{-# NOINLINE p_type #-}
p_type :: FunPtr (RVP -> IO (Ptr ()))
p_type = swigSym "swig_rv_type"
{-# NOINLINE p_type_name #-}
p_type_name :: FunPtr (RVP -> IO CString)
p_type_name = swigSym "swig_rv_type_name"
{-# NOINLINE p_own #-}
p_own :: FunPtr (RVP -> IO CInt)
p_own = swigSym "swig_rv_own"
{-# NOINLINE p_disown #-}
p_disown :: FunPtr (RVP -> IO ())
p_disown = swigSym "swig_rv_disown"
{-# NOINLINE p_free #-}
p_free :: FunPtr (RVP -> IO ())
p_free = swigSym "swig_rv_free"
{-# NOINLINE p_cast_ptr #-}
p_cast_ptr :: FunPtr (RVP -> Ptr () -> IO (Ptr ()))
p_cast_ptr = swigSym "swig_rv_cast_ptr"
{-# NOINLINE p_type_query #-}
p_type_query :: FunPtr (CString -> IO (Ptr ()))
p_type_query = swigSym "swig_rv_type_query"
{-# NOINLINE p_invoke #-}
p_invoke :: FunPtr (Entry -> CInt -> Ptr RVP -> CInt -> Ptr RVP -> Ptr RVP -> IO CInt)
p_invoke = swigSym "swig_hs_invoke"

rvKind :: RVP -> IO Int
rvKind v = fromIntegral <$> mkInt p_kind v

kNil, kNum, kStr, kList, kDict, kPtr :: Int
kNil = 0
kNum = 1
kStr = 2
kList = 3
kDict = 4
kPtr = 5

eF64, eI64, eBool :: Int
eF64 = 0
eI64 = 1
eBool = 2

rvNewList :: [RVP] -> IO RVP
rvNewList items = do
  l <- mkNewN p_new_list (fromIntegral (length items))
  zipWithM_ (\i x -> mkListSet p_list_set l i x) [0 ..] items
  return l

peekUtf8 :: CString -> CSize -> IO String
peekUtf8 p n = GF.peekCStringLen utf8 (p, fromIntegral n)

rvString :: RVP -> IO String
rvString v = alloca $ \pn -> do
  p <- mkStr p_str v pn
  n <- peek pn
  peekUtf8 p n

rvItems :: RVP -> IO [RVP]
rvItems v = do
  n <- mkSize p_len v
  forM (if n == 0 then [] else [0 .. n - 1]) (mkItem p_item v)

rvTypeDesc :: RVP -> IO String
rvTypeDesc v = do
  k <- rvKind v
  case () of
    _ | k == kNil -> return "Nothing"
      | k == kNum -> do
          r <- mkLL p_rows v
          c <- mkLL p_cols v
          return ("number(" ++ show r ++ "x" ++ show c ++ ")")
      | k == kStr -> return "String"
      | k == kList -> return "list"
      | k == kDict -> return "dict"
      | k == kPtr -> mkTypeName p_type_name v >>= peekCString
      | otherwise -> return "function"

-- | Frees a value, deleting the objects it still owns: nobody took them over
rvRelease :: RVP -> IO ()
rvRelease v = unless (v == nullPtr) $ do
  releaseOwned v
  mkUnit p_free v

releaseOwned :: RVP -> IO ()
releaseOwned v = do
  k <- rvKind v
  when (k == kPtr) $ do
    own <- mkInt p_own v
    when (own /= 0) $ do
      name <- mkTypeName p_type_name v >>= peekCString
      case swigDeleter name of
        Just del -> do
          mkUnit p_disown v
          p <- mkPtr p_ptr v
          t <- mkPtr p_type v
          deleteObject del p t
        Nothing -> return ()
  when (k == kList || k == kDict) $ rvItems v >>= mapM_ releaseOwned

deleteObject :: Entry -> Ptr () -> Ptr () -> IO ()
deleteObject del p t = do
  a <- mkNewPtr p_new_ptr p t 1
  _ <- callRaw del [a] 1
  return ()

-- | Host value to guest value; the continuation owns the new value
class ToRV a where
  withRV :: a -> (RVP -> IO r) -> IO r
  -- | The overload for this value is only known at run time: the call goes through the C++ dispatcher
  rvDynamic :: a -> Bool
  rvDynamic _ = False
  -- | Conversion of a list of a; numbers make a dense column, characters a string
  withRVList :: [a] -> (RVP -> IO r) -> IO r
  withRVList xs k = go xs []
    where
      go [] acc = rvNewList (reverse acc) >>= k
      go (y : ys) acc = withRV y (\r -> go ys (r : acc))

instance ToRV a => ToRV [a] where
  withRV = withRVList
  rvDynamic = any rvDynamic

instance ToRV Double where
  withRV x k = with (coerce x :: CDouble) $ \p -> mkNewF64 p_new_f64 1 1 p >>= k
  withRVList xs k = withArrayLen (coerce xs :: [CDouble]) $ \n p -> mkNewF64 p_new_f64 (fromIntegral n) 1 p >>= k

instance ToRV Float where
  withRV x = withRV (float2Double x)
  withRVList xs = withRVList (map float2Double xs)

instance ToRV Int where
  withRV x k = with (fromIntegral x) $ \p -> mkNewI64 p_new_i64 1 1 p >>= k
  withRVList xs k = withArrayLen (map fromIntegral xs) $ \n p -> mkNewI64 p_new_i64 (fromIntegral n) 1 p >>= k

instance ToRV Int64 where
  withRV x = withRV (fromIntegral x :: Int)
  withRVList xs = withRVList (map fromIntegral xs :: [Int])

instance ToRV Integer where
  withRV x = withRV (fromIntegral x :: Int)
  withRVList xs = withRVList (map fromIntegral xs :: [Int])

instance ToRV Bool where
  withRV x k = with (if x then 1 else 0) $ \p -> mkNewBool p_new_bool 1 1 p >>= k
  withRVList xs k = withArrayLen (map (\b -> if b then 1 else 0) xs) $ \n p -> mkNewBool p_new_bool (fromIntegral n) 1 p >>= k

instance ToRV Char where
  withRV c = withRVList [c]
  withRVList s k = GF.withCStringLen utf8 s $ \(p, n) -> mkNewStr p_new_str p (fromIntegral n) >>= k

instance ToRV () where
  withRV () k = mkNew0 p_new_nil >>= k

instance (ToRV a, ToRV b) => ToRV (a, b) where
  withRV (a, b) k = withRV a $ \ra -> withRV b $ \rb -> rvNewList [ra, rb] >>= k

instance (k ~ String, ToRV v) => ToRV (Map k v) where
  withRV m k = go (Map.toList m) []
    where
      go [] acc = do
        d <- mkNew0 p_new_dict
        forM_ (reverse acc) $ \(key, r) -> GF.withCStringLen utf8 key $ \(p, n) -> mkDictPush p_dict_push d p (fromIntegral n) r
        k d
      go ((key, x) : rest) acc = withRV x (\r -> go rest ((key, r) : acc))

-- | Guest value to host value: Nothing on a kind mismatch
class FromRV a where
  fromRV :: RVP -> IO (Maybe a)
  fromRVList :: RVP -> IO (Maybe [a])
  fromRVList v = do
    k <- rvKind v
    if k == kList
      then fmap sequence (rvItems v >>= mapM fromRV)
      else do
        dense <- denseVector v
        case dense of
          Nothing -> return Nothing
          Just items -> fmap sequence (forM items (\x -> withScalar x fromRV))

instance FromRV a => FromRV [a] where
  fromRV = fromRVList

data Scalar = SF64 Double | SI64 Int | SBool Bool

withScalar :: Scalar -> (RVP -> IO r) -> IO r
withScalar s k = case s of
  SF64 x -> withRV x (\v -> k v `finally` mkUnit p_free v)
  SI64 x -> withRV x (\v -> k v `finally` mkUnit p_free v)
  SBool x -> withRV x (\v -> k v `finally` mkUnit p_free v)

-- The entries of a dense numeric vector
denseVector :: RVP -> IO (Maybe [Scalar])
denseVector v = do
  k <- rvKind v
  sp <- mkInt p_is_sparse v
  r <- mkLL p_rows v
  c <- mkLL p_cols v
  if k /= kNum || sp /= 0 || (r > 1 && c > 1)
    then return Nothing
    else do
      e <- fromIntegral <$> mkInt p_elem v
      let n = fromIntegral (r * c)
      if e == eF64
        then Just . map (SF64 . (coerce :: CDouble -> Double)) <$> (mkF64Data p_f64_data v >>= peekArray n)
        else do
          xs <- mkI64Data p_i64_data v >>= peekArray n
          return (Just (map (if e == eI64 then SI64 . fromIntegral else SBool . (/= 0)) xs))

scalar :: RVP -> IO (Maybe Scalar)
scalar v = do
  d <- denseVector v
  r <- mkLL p_rows v
  c <- mkLL p_cols v
  return $ case d of
    Just [x] | r == 1 && c == 1 -> Just x
    _ -> Nothing

instance FromRV Double where
  fromRV v = do
    s <- scalar v
    return $ case s of
      Just (SF64 x) -> Just x
      Just (SI64 i) -> Just (fromIntegral i)
      _ -> Nothing

instance FromRV Int where
  fromRV v = do
    s <- scalar v
    return $ case s of
      Just (SI64 i) -> Just i
      _ -> Nothing

instance FromRV Bool where
  fromRV v = do
    s <- scalar v
    return $ case s of
      Just (SBool b) -> Just b
      _ -> Nothing

instance FromRV Char where
  fromRV _ = return Nothing
  fromRVList v = do
    k <- rvKind v
    if k == kStr then Just <$> rvString v else return Nothing

instance FromRV () where
  fromRV v = do
    k <- rvKind v
    return (if k == kNil then Just () else Nothing)

instance (FromRV a, FromRV b) => FromRV (a, b) where
  fromRV v = do
    k <- rvKind v
    items <- if k == kList then rvItems v else return []
    case items of
      [x, y] -> do
        a <- fromRV x
        b <- fromRV y
        return ((,) <$> a <*> b)
      _ -> return Nothing

instance FromRV v => FromRV (Map String v) where
  fromRV d = do
    k <- rvKind d
    if k /= kDict
      then return Nothing
      else do
        n <- mkSize p_len d
        kvs <- forM (if n == 0 then [] else [0 .. n - 1]) $ \i -> do
          key <- alloca $ \pn -> do
            p <- mkKey p_key d i pn
            peek pn >>= peekUtf8 p
          x <- mkItem p_item d i >>= fromRV
          return (fmap ((,) key) x)
        return (Map.fromList <$> sequence kvs)

-- | A wrapped object of any class
data Object = Object !(ForeignPtr ()) !(Ptr ())

-- | Dynamically typed value
data Value
  = VNone
  | VBool !Bool
  | VInt !Int
  | VDouble !Double
  | VString String
  | VList [Value]
  | VDict (Map String Value)
  -- | Numeric matrix with more than one row and column: rows, columns, column-major data
  | VMatrix !Int !Int [Double]
  | VObject Object

-- | Objects are equal when they are the same C++ object
instance Eq Object where
  Object a _ == Object b _ = a == b

instance Eq Value where
  a == b = case (a, b) of
    (VNone, VNone) -> True
    (VBool x, VBool y) -> x == y
    (VInt x, VInt y) -> x == y
    (VDouble x, VDouble y) -> x == y
    (VString x, VString y) -> x == y
    (VList x, VList y) -> x == y
    (VDict x, VDict y) -> x == y
    (VMatrix r c x, VMatrix r' c' y) -> r == r' && c == c' && x == y
    (VObject x, VObject y) -> x == y
    _ -> False

instance Show Value where
  showsPrec d v = case v of
    VNone -> showString "VNone"
    VBool b -> showParen (d > 10) (showString "VBool " . showsPrec 11 b)
    VInt i -> showParen (d > 10) (showString "VInt " . showsPrec 11 i)
    VDouble x -> showParen (d > 10) (showString "VDouble " . showsPrec 11 x)
    VString s -> showParen (d > 10) (showString "VString " . showsPrec 11 s)
    VList xs -> showParen (d > 10) (showString "VList " . showsPrec 11 xs)
    VDict m -> showParen (d > 10) (showString "VDict " . showsPrec 11 m)
    VMatrix r c xs -> showParen (d > 10) (showString "VMatrix " . showsPrec 11 r . showChar ' ' . showsPrec 11 c . showChar ' ' . showsPrec 11 xs)
    VObject _ -> showString "VObject"

-- | Conversion to a Value, for dictionaries of options
class ToValue a where
  toValue :: a -> Value

instance ToValue Value where toValue = id
instance ToValue Bool where toValue = VBool
instance ToValue Int where toValue = VInt
instance ToValue Double where toValue = VDouble
instance ToValue Char where toValue c = VString [c]
instance ToValue () where toValue () = VNone
instance {-# OVERLAPPING #-} ToValue String where toValue = VString
instance ToValue a => ToValue [a] where toValue = VList . map toValue
instance ToValue a => ToValue (Map String a) where toValue = VDict . Map.map toValue

instance ToRV Value where
  withRV v k = case v of
    VNone -> mkNew0 p_new_nil >>= k
    VBool b -> withRV b k
    VInt i -> withRV i k
    VDouble x -> withRV x k
    VString s -> withRV s k
    VList [] -> withRVList ([] :: [Double]) k
    VList xs -> withRV xs k
    VDict m -> withRV m k
    VMatrix r c xs -> withArray (coerce xs :: [CDouble]) $ \p -> mkNewF64 p_new_f64 (fromIntegral r) (fromIntegral c) p >>= k
    VObject (Object fp t) -> withForeignPtr fp $ \p -> mkNewPtr p_new_ptr p t 0 >>= k

instance FromRV Value where
  fromRV v = do
    k <- rvKind v
    case () of
      _ | k == kNil -> return (Just VNone)
        | k == kStr -> Just . VString <$> rvString v
        | k == kList -> fmap VList . sequence <$> (rvItems v >>= mapM fromRV)
        | k == kDict -> fmap VDict <$> fromRV v
        | k == kPtr -> do
            t <- mkPtr p_type v
            fmap (VObject . flip Object t) <$> takeObject v t
        | k == kNum -> do
            r <- fromIntegral <$> mkLL p_rows v
            c <- fromIntegral <$> mkLL p_cols v
            d <- denseVector v
            seq_ <- mkInt p_is_seq v
            case d of
              Just [x] | r == 1 && c == 1 && seq_ == 0 -> return (Just (scalarValue x))
              Just xs -> return (Just (VList (map scalarValue xs)))
              Nothing -> Just . VMatrix r c <$> denseData v r c
        | otherwise -> return Nothing
    where
      scalarValue (SF64 x) = VDouble x
      scalarValue (SI64 i) = VInt i
      scalarValue (SBool b) = VBool b

-- Column-major entries of a numeric matrix, dense or sparse
denseData :: RVP -> Int -> Int -> IO [Double]
denseData v r c = do
  sp <- mkInt p_is_sparse v
  if sp == 0
    then do
      e <- fromIntegral <$> mkInt p_elem v
      if e == eF64
        then (coerce :: [CDouble] -> [Double]) <$> (mkF64Data p_f64_data v >>= peekArray (r * c))
        else map fromIntegral <$> (mkI64Data p_i64_data v >>= peekArray (r * c))
    else do
      nnz <- fromIntegral <$> mkSize p_nnz v
      ci <- map fromIntegral <$> (mkI64Data p_colind v >>= peekArray (c + 1))
      ri <- map fromIntegral <$> (mkI64Data p_row v >>= peekArray nnz)
      nz <- (coerce :: [CDouble] -> [Double]) <$> (mkF64Data p_f64_data v >>= peekArray nnz)
      let entries = Map.fromList [ (ri !! k + j * r, nz !! k) | j <- [0 .. c - 1], k <- [ci !! j .. ci !! (j + 1) - 1] ]
      return [ Map.findWithDefault 0 i entries | i <- [0 .. r * c - 1] ]

-- | Takes over the object held by v, converted to type t; deletes it when garbage collected if owned
takeObject :: RVP -> Ptr () -> IO (Maybe (ForeignPtr ()))
takeObject v t = do
  k <- rvKind v
  if k /= kPtr
    then return Nothing
    else do
      p <- mkCast p_cast_ptr v t
      if p == nullPtr
        then return Nothing
        else do
          own <- mkInt p_own v
          name <- mkTypeName p_type_name v >>= peekCString
          mkUnit p_disown v
          fp <- case (own /= 0, swigDeleter name) of
            (True, Just del) -> do
              vt <- mkPtr p_type v
              FC.newForeignPtr p (deleteObject del p vt)
            _ -> newForeignPtr_ p
          return (Just fp)

-- | The guest value of a wrapped object, borrowed for the call
withObject :: ForeignPtr () -> Ptr () -> (RVP -> IO r) -> IO r
withObject fp t k = withForeignPtr fp $ \p -> mkNewPtr p_new_ptr p t 0 >>= k

-- | The same C++ object as an ancestor class of type t; keeps x alive
upcastObject :: ToRV s => s -> Ptr () -> (ForeignPtr () -> b) -> b
upcastObject x t mk = unsafePerformIO $ withRV x $ \v -> do
  p <- mkCast p_cast_ptr v t
  mkUnit p_free v
  when (p == nullPtr) $ swigThrow (-5) "upcast to an unrelated class"
  mk <$> FC.newForeignPtr p (x `seq` return ())
{-# NOINLINE upcastObject #-}

typeQuery :: String -> Ptr ()
typeQuery name = unsafePerformIO $ do
  evaluate swigInit
  t <- withCString name (mkQuery p_type_query)
  when (t == nullPtr) $ swigThrow (-3) ("unknown SWIG type " ++ name)
  return t

-- | Kinds of argument types, used to resolve overloads at compile time
type family Kind (a :: Type) :: Type

data KF64
data KI64
data KBool
data KStr
data KUnit
data KValue
data KList k
data KMap k
data KPair a b

type instance Kind Double = KF64
type instance Kind Float = KF64
type instance Kind Int = KI64
type instance Kind Int64 = KI64
type instance Kind Integer = KI64
type instance Kind Bool = KBool
type instance Kind () = KUnit
type instance Kind Value = KValue
type instance Kind [a] = KListOf a
type instance Kind (Map k v) = KMap (Kind v)
type instance Kind (a, b) = KPair (Kind a) (Kind b)

type family KListOf (a :: Type) :: Type where
  KListOf Char = KStr
  KListOf a = KList (Kind a)

type family Elem (x :: Nat) (ys :: [Nat]) :: Bool where
  Elem x '[] = 'False
  Elem x (x ': ys) = 'True
  Elem x (y ': ys) = Elem x ys

-- | Candidates in both lists, in the order of the first
type family Inter (xs :: [Nat]) (ys :: [Nat]) :: [Nat] where
  Inter '[] ys = '[]
  Inter (x ': xs) ys = If (Elem x ys) (x ': Inter xs ys) (Inter xs ys)

-- | The first candidate: the C++ dispatcher tries them in this order; msg names the function and its accepted types
type family Pick (msg :: ErrorMessage) (xs :: [Nat]) :: Nat where
  Pick msg (x ': xs) = x
  Pick msg '[] = GHC.TypeLits.TypeError msg

-- | An argument type left open, as by a literal, resolves to n; known types are left alone
class LitDefault (n :: Type) (a :: Type)

instance {-# INCOHERENT #-} (a ~ n) => LitDefault n a
instance LitDefault n a => LitDefault n [a]
instance (LitDefault n a, LitDefault n b) => LitDefault n (a, b)
instance (k ~ String, LitDefault Value v) => LitDefault n (Map k v)
instance LitDefault n Char
instance LitDefault n Double
instance LitDefault n Float
instance LitDefault n Int
instance LitDefault n Int64
instance LitDefault n Integer
instance LitDefault n Bool
instance LitDefault n ()
instance LitDefault n Value

-- | The entry of the candidate the type families chose
pickEntry :: Entry -> [Entry] -> Integer -> [Arg] -> Entry
pickEntry disp es k args
  | any (\(Arg d _) -> d) args = disp
  | otherwise = es !! fromIntegral k

-- | An argument of a call
data Arg = Arg Bool (forall r. (RVP -> IO r) -> IO r)

arg :: ToRV a => a -> Arg
arg x = Arg (rvDynamic x) (withRV x)

withArgs :: [Arg] -> ([RVP] -> IO r) -> IO r
withArgs args body = go args []
  where
    go [] acc = body (reverse acc)
    go (Arg _ w : rest) acc = w (\r -> go rest (r : acc))

-- Calls an entry; frees the arguments; returns the non-null outputs or throws
callRaw :: Entry -> [RVP] -> Int -> IO [RVP]
callRaw e argv nout = do
  let n0 = max 1 nout
  allocaArray n0 $ \resv -> withArrayLen argv $ \argc pargv -> alloca $ \perr -> do
    pokeArray resv (replicate n0 nullPtr)
    poke perr nullPtr
    code <- mkInvoke p_invoke e (fromIntegral n0) resv (fromIntegral argc) pargv perr
    mapM_ rvRelease argv
    outs <- filter (/= nullPtr) <$> peekArray n0 resv
    if code /= 0
      then do
        err <- peek perr
        msg <- if err == nullPtr then return "" else rvString err `finally` mkUnit p_free err
        mapM_ rvRelease outs
        swigThrow (fromIntegral code) msg
      else return outs

-- | Calls an entry with converted arguments; k converts the outputs
callIO :: Entry -> [Arg] -> Int -> ([RVP] -> IO r) -> IO r
callIO e args nout k = do
  evaluate swigInit
  -- Haskell output first, as C++ writes to the same stdout
  hFlush stdout
  outs <- withArgs args (\argv -> callRaw e argv nout)
  k outs `finally` mapM_ rvRelease outs

-- | As callIO, for a call without side effects
{-# NOINLINE pureCall #-}
pureCall :: Entry -> [Arg] -> Int -> ([RVP] -> IO r) -> r
pureCall e args nout k = unsafePerformIO (callIO e args nout k)

-- | As callIO, with a failure as Left
callTry :: Entry -> [Arg] -> Int -> ([RVP] -> IO r) -> IO (Either SwigError r)
callTry e args nout k = try (callIO e args nout k)

-- | As pureCall, with a failure as Left
{-# NOINLINE pureTry #-}
pureTry :: Entry -> [Arg] -> Int -> ([RVP] -> IO r) -> Either SwigError r
pureTry e args nout k = unsafePerformIO (callTry e args nout k)

take1 :: forall a. FromRV a => RVP -> IO a
take1 v = do
  r <- fromRV v
  case r of
    Just x -> return x
    Nothing -> do
      d <- rvTypeDesc v
      swigThrow (-5) ("cannot convert " ++ d ++ " to the declared result type")

out0 :: [RVP] -> IO ()
out0 _ = return ()

out1 :: FromRV a => [RVP] -> IO a
out1 (v : _) = take1 v
out1 [] = swigThrow (-3) "missing output"

missingOutput :: IO a
missingOutput = swigThrow (-3) "missing output"

-- Directors: a C++ virtual method calls a Haskell closure through a SWIG_RV_FUN value

-- | Result of an override: run the C++ implementation, or a value
data DirResult = DirBase | forall a. ToRV a => DirValue a

-- | Dispatches a virtual method call by C++ method name; the arguments are borrowed
type DirectorFn = String -> [RVP] -> IO DirResult

data Keep = forall a. Keep a

type InvokeC = Ptr () -> CInt -> Ptr RVP -> IO RVP
type DropC = Ptr () -> IO ()

foreign import ccall "wrapper" mkInvokeC :: InvokeC -> IO (FunPtr InvokeC)
foreign import ccall "wrapper" mkDropC :: DropC -> IO (FunPtr DropC)
foreign import ccall unsafe "dynamic" mkNewFun :: FunPtr (Ptr () -> FunPtr InvokeC -> FunPtr DropC -> IO RVP) -> Ptr () -> FunPtr InvokeC -> FunPtr DropC -> IO RVP
foreign import ccall unsafe "dynamic" mkNewErr :: FunPtr (CString -> CSize -> CInt -> IO RVP) -> CString -> CSize -> CInt -> IO RVP

{-# NOINLINE p_new_fun #-}
p_new_fun :: FunPtr (Ptr () -> FunPtr InvokeC -> FunPtr DropC -> IO RVP)
p_new_fun = swigSym "swig_rv_new_fun"
{-# NOINLINE p_new_base #-}
p_new_base :: FunPtr (IO RVP)
p_new_base = swigSym "swig_rv_new_base"
{-# NOINLINE p_new_err #-}
p_new_err :: FunPtr (CString -> CSize -> CInt -> IO RVP)
p_new_err = swigSym "swig_rv_new_err"

-- Frees the invoke closure and the context of a director value
{-# NOINLINE directorDrop #-}
directorDrop :: FunPtr DropC
directorDrop = unsafePerformIO $ mkDropC $ \ctx -> do
  let sp = castPtrToStablePtr ctx :: StablePtr (FunPtr InvokeC)
  deRefStablePtr sp >>= freeHaskellFunPtr
  freeStablePtr sp

-- | A director closure; results stay alive until C++ has converted them (the call with no arguments)
directorRV :: DirectorFn -> IO RVP
directorRV f = do
  keep <- newIORef []
  inv <- mkInvokeC (invoke keep)
  sp <- newStablePtr inv
  mkNewFun p_new_fun (castStablePtrToPtr sp) inv directorDrop
  where
    invoke keep _ argc argv
      | argc == 0 = do
          modifyIORef keep (drop 1)
          return nullPtr
      | otherwise = do
          (m, as) <- splitAt 1 <$> peekArray (fromIntegral argc) argv
          name <- case m of
            [v] -> maybe "" id <$> fromRV v
            _ -> return ""
          r <- try (f name as)
          case r of
            Right DirBase -> do
              modifyIORef keep (Nothing :)
              mkNew0 p_new_base
            Right (DirValue x) -> do
              modifyIORef keep (Just (Keep x) :)
              withRV x return
            Left e -> do
              modifyIORef keep (Nothing :)
              let cancelled = case fromException e :: Maybe AsyncException of
                    Just _ -> 1
                    Nothing -> 0
              -- The message itself may throw; nothing may escape into C++
              shown <- try (evaluate (forceString (displayException (e :: SomeException))))
              let msg = "Haskell " ++ name ++ "(): " ++ either (\(_ :: SomeException) -> "exception") id shown
              GF.withCStringLen utf8 msg $ \(p, n) -> mkNewErr p_new_err p (fromIntegral n) cancelled

forceString :: String -> String
forceString str = length str `seq` str

-- | The first output, owned by nobody on the Haskell side: the GC never deletes it (see release)
out1Unmanaged :: FromRV a => [RVP] -> IO a
out1Unmanaged (v : _) = mkUnit p_disown v >> take1 v
out1Unmanaged [] = swigThrow (-3) "missing output"

-- | Deletes an object now, through its delete entry
deleteNow :: ToRV a => Entry -> a -> IO ()
deleteNow del x = withRV x $ \v -> do
  p <- mkPtr p_ptr v
  t <- mkPtr p_type v
  mkUnit p_free v
  deleteObject del p t

-- | An argument already converted
argRV :: RVP -> Arg
argRV p = Arg False (\k -> k p)

-- Values and their mutation: a non-const method changes a private copy, in ST

-- | An object being changed in ST: a copy nobody else sees
newtype Mutable s a = Mutable a

-- | Classes with a copy constructor
class Copyable a where
  copyIO :: a -> IO a

-- | A private copy to change
thaw :: Copyable a => a -> ST s (Mutable s a)
thaw x = Mutable <$> unsafeIOToST (copyIO x)

-- | A copy of the current state
freeze :: Copyable a => Mutable s a -> ST s a
freeze (Mutable x) = unsafeIOToST (copyIO x)

-- | A copy of x changed by the ST action
modify :: Copyable a => a -> (forall s. Mutable s a -> ST s r) -> a
modify x act = runST $ do
  mx <- thaw x
  _ <- act mx
  let Mutable y = mx
  return y
