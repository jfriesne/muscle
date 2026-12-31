/* This file is Copyright 2000-2026 Meyer Sound Laboratories Inc.  See the included LICENSE.txt file for details. */

#include "util/ByteBuffer.h"
#include "util/OutputPrinter.h"
#include "util/Queue.h"
#include "message/Message.h"

namespace muscle {

using namespace muscle_private;

static MessageRef::ItemPool _messagePool;
MessageRef::ItemPool * GetMessagePool() {return &_messagePool;}

static DummyConstMessageRef _emptyMsgRef(_messagePool.GetDefaultObject());
const ConstMessageRef & GetEmptyMessageRef() {return _emptyMsgRef;}

// NOLINTBEGIN -- avoid clang-tidy warnings about X not being in parentheses
#define DECLARECLONE(X)                           \
   AbstractDataArrayRef X :: Clone() const        \
   {                                              \
      AbstractDataArrayRef ref(NEWFIELD(X));      \
      *(static_cast<X*>(ref())) = *this;          \
      MRETURN_ON_ERROR(ref()->MakeIndependent()); \
      return ref;                                 \
   }                                              \
   MUSCLE_ABSORB_SEMICOLON
// NOLINTEND

#ifdef MUSCLE_DISABLE_MESSAGE_FIELD_POOLS
# define NEWFIELD(X)  new X
# define DECLAREFIELDTYPE(X) DECLARECLONE(X)
#else
# define NEWFIELD(X)  _pool##X.ObtainObject()
# define DECLAREFIELDTYPE(X) static ObjectPool<X> _pool##X; DECLARECLONE(X)
#endif

MessageRef GetMessageFromPool(uint32 what)
{
   MessageRef ref(_messagePool.ObtainObject());
   ref()->what = what;
   return ref;
}

MessageRef GetMessageFromPool(const Message & copyMe)
{
   MessageRef ref(_messagePool.ObtainObject());
   *(ref()) = copyMe;
   return ref;
}

MessageRef GetMessageFromPool(const uint8 * flatBytes, uint32 numBytes)
{
   MessageRef ref(_messagePool.ObtainObject());
   MRETURN_ON_ERROR(ref()->UnflattenFromBytes(flatBytes, numBytes));
   return ref;
}

MessageRef GetMessageFromPool(ObjectPool<Message> & pool, uint32 what)
{
   MessageRef ref(pool.ObtainObject());
   ref()->what = what;
   return ref;
}

MessageRef GetMessageFromPool(ObjectPool<Message> & pool, const Message & copyMe)
{
   MessageRef ref(pool.ObtainObject());
   *(ref()) = copyMe;
   return ref;
}

MessageRef GetMessageFromPool(ObjectPool<Message> & pool, const uint8 * flatBytes, uint32 numBytes)
{
   MessageRef ref(pool.ObtainObject());
   MRETURN_ON_ERROR(ref()->UnflattenFromBytes(flatBytes, numBytes));
   return ref;
}

MessageRef GetLightweightCopyOfMessageFromPool(const Message & copyMe)
{
   MessageRef ref(_messagePool.ObtainObject());
   ref()->BecomeLightweightCopyOf(copyMe);
   return ref;
}

MessageRef GetLightweightCopyOfMessageFromPool(ObjectPool<Message> & pool, const Message & copyMe)
{
   MessageRef ref(pool.ObtainObject());
   ref()->BecomeLightweightCopyOf(copyMe);
   return ref;
}

template <class DataType> class FixedSizeDataArray : public AbstractDataArray
{
public:
   FixedSizeDataArray() {/* empty */}

   virtual uint32 GetNumItems() const {return _data.GetNumItems();}

   virtual void Clear(bool releaseDataBuffers) {_data.Clear(releaseDataBuffers);}
   virtual void Normalize() {_data.Normalize();}
   virtual void Sort(uint32 from, uint32 to) {_data.Sort(from, to);}

   virtual status_t AddDataItem(const void * item, uint32 size)
   {
      return (size == sizeof(DataType)) ? (item ? _data.AddTail(*(reinterpret_cast<const DataType *>(item))) : _data.AddTail()) : B_BAD_ARGUMENT;
   }

   virtual status_t PrependDataItem(const void * item, uint32 size)
   {
      return (size == sizeof(DataType)) ? (item ? _data.AddHead(*(reinterpret_cast<const DataType *>(item))) : _data.AddHead()) : B_BAD_ARGUMENT;
   }

   virtual uint32 GetItemSize(uint32 /*index*/) const {return sizeof(DataType);}
   virtual status_t RemoveDataItem(uint32 index) {return _data.RemoveItemAt(index);}

   virtual status_t FindDataItem(uint32 index, const void ** setDataLoc) const
   {
      if (index < _data.GetNumItems())
      {
         *setDataLoc = &_data[index];
         return (*setDataLoc) ? B_NO_ERROR : B_DATA_NOT_FOUND;
      }
      return B_DATA_NOT_FOUND;
   }

   virtual status_t ReplaceDataItem(uint32 index, const void * data, uint32 size)
   {
      return (size == sizeof(DataType)) ? _data.ReplaceItemAt(index, *(static_cast<const DataType *>(data))) : B_BAD_ARGUMENT;
   }

   virtual bool ElementsAreFixedSize() const {return true;}

   virtual bool IsFlattenable() const {return true;}

   DataType & ItemAt(uint32 i) {return _data[i];}
   const DataType & ItemAt(uint32 i) const {return _data[i];}

   FixedSizeDataArray<DataType> & operator=(const FixedSizeDataArray<DataType> & rhs)
   {
      if (this != &rhs) _data = rhs._data;
      return *this;
   }

protected:
   virtual bool AreContentsEqual(const AbstractDataArray * rhs) const
   {
      const FixedSizeDataArray<DataType> * trhs = dynamic_cast<const FixedSizeDataArray<DataType> *>(rhs);
      if (trhs == NULL) return false;

      for (int32 i=GetLastValidIndex(); i>=0; i--) if (ItemAt(i) != trhs->ItemAt(i)) return false;
      return true;
   }

   Queue<DataType> _data;
};

static void PrintItemPreamble(const OutputPrinter & p, uint32 idx)
{
   p.printf("    " UINT32_FORMAT_SPEC ". ", idx);
}

// An field of ephemeral objects that won't be flattened
class TagDataArray : public FixedSizeDataArray<RefCountableRef>
{
public:
   TagDataArray() {/* empty */}

   virtual void TemplatedFlatten(DataFlattener, uint32) const
   {
      MCRASH("Message::TagDataArray:TemplatedFlatten()  This method should never be called!");
   }

   // Flattenable interface
   virtual uint32 TemplatedFlattenedSize(uint32) const {return 0;}  // tags don't get flattened, so they take up no space

   virtual status_t TemplatedUnflatten(DataUnflattener &)
   {
      return B_UNIMPLEMENTED;  // Should never be called, but could be if someone hand-crafts a weird Message buffer
   }

   virtual uint32 TemplatedTypeCode() const {return B_TAG_TYPE;}

   virtual AbstractDataArrayRef Clone() const;

   virtual bool IsFlattenable() const {return false;}

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      // This is the best we can do, since we don't know our elements' types
      return TypeCode() + GetNumItems();
   }

   virtual RefCountableRef GetItemAtAsRefCountableRef(uint32 idx) const {return ItemAt(idx);}

   static void PrintItemDescription(const OutputPrinter & p, uint32 idx, const RefCountableRef & tag)
   {
      PrintItemPreamble(p, idx);
      p.printf("%p\n", tag());
   }

   // Deliberately not overriding MakeIndependent() to call EnsureRefIsPrivate()
   // because tag-objects are not generally meant to be duplicated in any case.
   virtual status_t MakeIndependent()
   {
      // This method is only defined here to cause an error if/when someone else tries to define it elsewhere
      return FixedSizeDataArray<RefCountableRef>::MakeIndependent();
   }

protected:
   virtual void Print(const OutputPrinter & p, uint32) const
   {
      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) PrintItemDescription(p, i, _data[i]);
   }
};
DECLAREFIELDTYPE(TagDataArray);

// a field of flattened objects, where all flattened objects are guaranteed to be the same size flattened
template <class DataType, int FlatItemSize, uint32 ItemTypeCode> class FixedSizeFlatObjectArray : public FixedSizeDataArray<DataType>
{
public:
   FixedSizeFlatObjectArray()
   {
      // empty
   }

   virtual void TemplatedFlatten(DataFlattener flat, uint32 maxItemsToFlatten) const
   {
      const uint32 numItems = muscleMin(this->_data.GetNumItems(), maxItemsToFlatten);
      for (uint32 i=0; i<numItems; i++) flat.WriteFlat(this->_data[i]);
   }

   // Flattenable interface
   virtual uint32 TemplatedFlattenedSize(uint32 maxItemsToFlatten) const {return muscleMin(maxItemsToFlatten, this->_data.GetNumItems()) * FlatItemSize;}

   virtual status_t TemplatedUnflatten(DataUnflattener & unflat)
   {
      const uint32 numBytes = unflat.GetNumBytesAvailable();
      if ((numBytes % FlatItemSize) != 0)
      {
         LogTime(MUSCLE_LOG_DEBUG, "FixedSizeDataArray %p:  Unexpected numBytes " UINT32_FORMAT_SPEC "/" UINT32_FORMAT_SPEC "\n", this, numBytes, FlatItemSize);
         return B_BAD_ARGUMENT;  // length must be an even multiple of item size, or something's wrong!
      }

      this->_data.Clear();  // this is to ensure the data is normalized after we're done

      const uint32 numItems = numBytes / FlatItemSize;
      MRETURN_ON_ERROR(this->_data.EnsureSize(numItems, true));

      for (uint32 i=0; i<numItems; i++)
      {
         const DataUnflattenerReadLimiter<DataUnflattener> readLimiter(unflat, FlatItemSize);  // so temp.Unflatten() doesn't "see" more bytes than he is entitled to
         MRETURN_ON_ERROR(this->_data[i].Unflatten(unflat));
      }
      return unflat.GetStatus();
   }

   virtual uint32 TemplatedTypeCode() const {return ItemTypeCode;}

protected:
   virtual void Print(const OutputPrinter & p, uint32) const
   {
      const uint32 numItems = this->GetNumItems();
      for (uint32 i=0; i<numItems; i++)
      {
         PrintItemPreamble(p, i);
         PrintItem(p, this->_data[i]);
         p.putc('\n');
      }
   }

   virtual void PrintItem(const OutputPrinter & p, const DataType & item) const = 0;
};

/* This class handles storage of all the primitive numeric types for us. */
template <class DataType> class PrimitiveTypeDataArray : public FixedSizeDataArray<DataType>
{
public:
   PrimitiveTypeDataArray() {/* empty */}

   virtual void TemplatedFlatten(DataFlattener flat, uint32 maxItemsToFlatten) const
   {
      const uint32 numItems = muscleMin(this->_data.GetNumItems(), maxItemsToFlatten);
      for (uint32 i=0; i<numItems; i++) flat.WritePrimitive(this->_data[i]);
   }

   virtual status_t TemplatedUnflatten(DataUnflattener & unflat)
   {
      const uint32 numBytes = unflat.GetNumBytesAvailable();
      if (numBytes % sizeof(DataType))
      {
         LogTime(MUSCLE_LOG_DEBUG, "PrimitiveTypeDataArray %p:  Unexpected numBytes " UINT32_FORMAT_SPEC "/" UINT32_FORMAT_SPEC "\n", this, numBytes, (uint32) sizeof(DataType));
         return B_BAD_ARGUMENT;  // length must be an even multiple of item size, or something's wrong!
      }

      this->_data.Clear();  // necessary to ensure the Queue is normalized below

      const uint32 numItems = numBytes / sizeof(DataType);
      MRETURN_ON_ERROR(this->_data.EnsureSize(numItems, true));

      // Note that typically you can't rely on the contents of a Queue object to
      // be stored in a memory-contiguous array like this, but in this case we've
      // called Clear() and then EnsureSize(), so we are guaranteed that the field's
      // HeadPointer() is placed at the front of the ring-buffer, so it's safe to do this.  --jaf
      return unflat.ReadPrimitives(this->_data.HeadPointer(), numItems);
   }

   // Flattenable interface
   virtual uint32 TemplatedFlattenedSize(uint32 maxItemsToFlatten) const {return muscleMin(maxItemsToFlatten, this->_data.GetNumItems()) * sizeof(DataType);}

protected:
   virtual const char * GetFormatString() const = 0;

   virtual void Print(const OutputPrinter & p, uint32) const
   {
      const uint32 numItems = this->GetNumItems();
      for (uint32 i=0; i<numItems; i++)
      {
         PrintItemPreamble(p, i);

         p.putc('[');
         p.printf(GetFormatString(), this->ItemAt(i));
         p.puts("]\n");
      }
   }
};

static String PointToString(const Point & p)
{
   char buf[128]; muscleSprintf(buf, "Point: x=%f y=%f", p.x(), p.y());
   return buf;
}

class PointDataArray : public FixedSizeFlatObjectArray<Point,sizeof(Point),B_POINT_TYPE>
{
public:
   PointDataArray() {/* empty */}
   virtual AbstractDataArrayRef Clone() const;
   virtual void PrintItem(const OutputPrinter & p, const Point & q) const {p.puts(PointToString(q)());}

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      uint32 ret = TypeCode() + GetNumItems();

      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) ret += (i+1)*_data[i].CalculateChecksum();

      return ret;
   }
};
DECLAREFIELDTYPE(PointDataArray);

static String RectToString(const Rect & r)
{
   char buf[256]; muscleSprintf(buf, "Rect: leftTop=(%f,%f) rightBottom=(%f,%f)", r.left(), r.top(), r.right(), r.bottom());
   return buf;
}

class RectDataArray : public FixedSizeFlatObjectArray<Rect,sizeof(Rect),B_RECT_TYPE>
{
public:
   RectDataArray() {/* empty */}
   virtual AbstractDataArrayRef Clone() const;
   virtual void PrintItem(const OutputPrinter & p, const Rect & r) const {p.puts(RectToString(r)());}

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      uint32 ret = TypeCode() + GetNumItems();

      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) ret += (i+1)*_data[i].CalculateChecksum();

      return ret;
   }
};
DECLAREFIELDTYPE(RectDataArray);

class Int8DataArray : public PrimitiveTypeDataArray<int8>
{
public:
   Int8DataArray() {/* empty */}

   virtual uint32 TemplatedTypeCode() const {return B_INT8_TYPE;}

   virtual const char * GetFormatString() const {return "%i";}

   virtual AbstractDataArrayRef Clone() const;

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      uint32 ret = TypeCode() + GetNumItems();

      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) ret += (i+1)*((uint32)_data[i]);

      return ret;
   }
};
DECLAREFIELDTYPE(Int8DataArray);

class BoolDataArray : public PrimitiveTypeDataArray<bool>
{
public:
   BoolDataArray() {/* empty */}

   virtual uint32 TemplatedTypeCode() const {return B_BOOL_TYPE;}

   virtual const char * GetFormatString() const {return "%i";}

   virtual AbstractDataArrayRef Clone() const;

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      uint32 ret = TypeCode() + GetNumItems();

      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) ret += (i+1)*(_data[i] ? 1 : 0);

      return ret;
   }
};
DECLAREFIELDTYPE(BoolDataArray);

class Int16DataArray : public PrimitiveTypeDataArray<int16>
{
public:
   Int16DataArray() {/* empty */}

   virtual uint32 TemplatedTypeCode() const {return B_INT16_TYPE;}

   virtual const char * GetFormatString() const {return "%i";}

   virtual AbstractDataArrayRef Clone() const;

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      uint32 ret = TypeCode() + GetNumItems();

      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) ret += (i+1)*((uint32)_data[i]);

      return ret;
   }
};
DECLAREFIELDTYPE(Int16DataArray);

class Int32DataArray : public PrimitiveTypeDataArray<int32>
{
public:
   Int32DataArray() {/* empty */}

   virtual uint32 TemplatedTypeCode() const {return B_INT32_TYPE;}

   virtual const char * GetFormatString() const {return INT32_FORMAT_SPEC;}

   virtual AbstractDataArrayRef Clone() const;

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      uint32 ret = TypeCode() + GetNumItems();

      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) ret += (i+1)*((uint32)_data[i]);

      return ret;
   }
};
DECLAREFIELDTYPE(Int32DataArray);

class Int64DataArray : public PrimitiveTypeDataArray<int64>
{
public:
   Int64DataArray() {/* empty */}

   virtual uint32 TemplatedTypeCode() const {return B_INT64_TYPE;}

   virtual const char * GetFormatString() const {return INT64_FORMAT_SPEC;}

   virtual AbstractDataArrayRef Clone() const;

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      uint32 ret = TypeCode() + GetNumItems();

      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) ret += (i+1)*CalculatePODChecksum(_data[i]);

      return ret;
   }
};
DECLAREFIELDTYPE(Int64DataArray);

class FloatDataArray : public PrimitiveTypeDataArray<float>
{
public:
   FloatDataArray() {/* empty */}

   virtual uint32 TemplatedTypeCode() const {return B_FLOAT_TYPE;}

   virtual const char * GetFormatString() const {return "%f";}

   virtual AbstractDataArrayRef Clone() const;

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      uint32 ret = TypeCode() + GetNumItems();

      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) ret += (i+1)*CalculatePODChecksum(_data[i]);

      return ret;
   }
};
DECLAREFIELDTYPE(FloatDataArray);

class DoubleDataArray : public PrimitiveTypeDataArray<double>
{
public:
   DoubleDataArray() {/* empty */}

   virtual uint32 TemplatedTypeCode() const {return B_DOUBLE_TYPE;}

   virtual const char * GetFormatString() const {return "%lf";}

   virtual AbstractDataArrayRef Clone() const;

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      uint32 ret = TypeCode() + GetNumItems();

      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) ret += (i+1)*CalculatePODChecksum(_data[i]);

      return ret;
   }
};
DECLAREFIELDTYPE(DoubleDataArray);

class PointerDataArray : public FixedSizeDataArray<void *>
{
public:
   PointerDataArray() {/* empty */}

   virtual uint32 TemplatedTypeCode() const {return B_POINTER_TYPE;}

   virtual const char * GetFormatString() const {return "%p";}

   virtual bool IsFlattenable() const {return false;}

   virtual void TemplatedFlatten(DataFlattener, uint32) const
   {
      MCRASH("Message::PointerDataArray:TemplatedFlatten()  This method should never be called!");
   }

   virtual uint32 TemplatedFlattenedSize(uint32) const {return 0;}  // pointers don't get flattened, so they take up no space

   virtual status_t TemplatedUnflatten(DataUnflattener &)
   {
      return B_UNIMPLEMENTED;  // should never be called, but could be if someone hand-crafts a weird Message buffer
   }

   virtual AbstractDataArrayRef Clone() const;

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      return TypeCode() + GetNumItems();  // Best we can do, since pointer equivalence is not well defined
   }

protected:
   virtual void Print(const OutputPrinter & p, uint32) const
   {
      const uint32 numItems = this->GetNumItems();
      for (uint32 i=0; i<numItems; i++)
      {
         PrintItemPreamble(p, i);
         p.printf("[%p]\n", this->ItemAt(i));
      }
   }
};
DECLAREFIELDTYPE(PointerDataArray);

static bool CompareFlatCountables(const FlatCountable * optMyFC, const FlatCountable * optHisFC)
{
   if ((optMyFC != optHisFC)&&((optMyFC)||(optHisFC)))  // semi-paranoia
   {
      if ((optMyFC != NULL) != (optHisFC != NULL)) return false;

      const ByteBuffer * myBuf  = dynamic_cast<const ByteBuffer *>(optMyFC);
      const ByteBuffer * hisBuf = dynamic_cast<const ByteBuffer *>(optHisFC);
      if ((myBuf)&&(hisBuf))
      {
         if (*myBuf != *hisBuf) return false;
      }
      else
      {
         if (optMyFC->FlattenedSize() != optHisFC->FlattenedSize()) return false;

         ByteBuffer tempMyBuf, tempHisBuf;
         if ( (myBuf == NULL)&&( optMyFC->FlattenToByteBuffer( tempMyBuf).IsError())) return false;
         if ((hisBuf == NULL)&&(optHisFC->FlattenToByteBuffer(tempHisBuf).IsError())) return false;
         if ((myBuf ? *myBuf : tempMyBuf) != (hisBuf ? *hisBuf : tempHisBuf)) return false;
      }
   }

   return true;
}

// If they are flat-countable, we'll compare their contents, otherwise we can only compare the pointers
static bool CompareRefCountables(const RefCountable * optMyRC, const RefCountable * optHisRC)
{
   const FlatCountable * optMyFC  = dynamic_cast<const FlatCountable *>(optMyRC);
   const FlatCountable * optHisFC = dynamic_cast<const FlatCountable *>(optHisRC);
   return ((optMyFC)||(optHisFC)) ? CompareFlatCountables(optMyFC, optHisFC) : (optMyRC == optHisRC);
}

template<typename RefType> bool IsVoidPointerToNonNullRef(const void * item) {return ((item)&&(static_cast<const RefType *>(item)->GetItemPointer() != NULL));}

// An abstract field of FlatCountableRefs.
template <class RefType, uint32 ItemTypeCode> class FlatCountableRefDataArray : public FixedSizeDataArray<RefType>
{
public:
   FlatCountableRefDataArray() {/* empty */}

   // these methods are overridden to make sure the user doesn't try to sneak in a NULL reference via a call to e.g. msg.AddData(fn, B_MESSAGE_TYPE, &nullMsgRef)
   virtual status_t AddDataItem(                  const void * item, uint32 size) {return IsVoidPointerToNonNullRef<RefType>(item) ? FixedSizeDataArray<RefType>::AddDataItem    (item, size) : B_BAD_ARGUMENT;}
   virtual status_t PrependDataItem(              const void * item, uint32 size) {return IsVoidPointerToNonNullRef<RefType>(item) ? FixedSizeDataArray<RefType>::PrependDataItem(item, size) : B_BAD_ARGUMENT;}
   virtual status_t ReplaceDataItem(uint32 index, const void * item, uint32 size) {return IsVoidPointerToNonNullRef<RefType>(item) ? FixedSizeDataArray<RefType>::ReplaceDataItem(index, item, size) : B_BAD_ARGUMENT;}

   virtual uint32 GetItemSize(uint32 index) const
   {
      const FlatCountable * item = this->ItemAt(index)();
      return item ? item->FlattenedSize() : 0;
   }

   virtual uint32 TemplatedTypeCode() const {return ItemTypeCode;}

   virtual bool ElementsAreFixedSize() const {return false;}

   /** Whether or not we should write the number-of-items element when we flatten this field.
     * Older versions of muscle didn't do this for MessageDataArray objects, so we need to
     * maintain that behaviour so that we don't break compatibility.  (bleah)
     */
   virtual bool ShouldWriteNumItems() const {return true;}

   virtual void TemplatedFlatten(DataFlattener flat, uint32 maxItemsToFlatten) const
   {
      const uint32 numItems = muscleMin(this->_data.GetNumItems(), maxItemsToFlatten);

      uint8 * writeCountToThisLocation;
      if (ShouldWriteNumItems())
      {
         writeCountToThisLocation = flat.GetCurrentWritePointer();  // we'll write to this location at the end, once we know the exact count
         MPRINT_ON_ERROR("TemplatedFlatten::SeekRelative()", flat.SeekRelative(sizeof(uint32)));
      }
      else writeCountToThisLocation = NULL;

      uint32 numWritten = 0;
      for (uint32 i=0; i<numItems; i++)
      {
         const FlatCountable * next = this->ItemAt(i)();
         if (next)
         {
            flat.WriteFlatWithLengthPrefix(*next);
            numWritten++;
         }
      }
      if (writeCountToThisLocation) DefaultEndianConverter::Export(numWritten, writeCountToThisLocation);
   }

   virtual uint32 TemplatedFlattenedSize(uint32 maxItemsToFlatten) const
   {
      uint32 numBytes = ShouldWriteNumItems() ? sizeof(uint32) : 0;

      const uint32 numItems = muscleMin(maxItemsToFlatten, this->GetNumItems());
      for (uint32 i=0; i<numItems; i++)
      {
         const FlatCountable * next = this->ItemAt(i)();
         if (next) numBytes += (sizeof(uint32) + GetItemSize(i));
      }
      return numBytes;
   }

   virtual RefCountableRef GetItemAtAsRefCountableRef(uint32 idx) const {return this->ItemAt(idx).GetRefCountableRef();}

   virtual status_t MakeIndependent()
   {
      const uint32 numItems = this->GetNumItems();
      for (uint32 i=0; i<numItems; i++)
      {
         RefType & fcRef = this->ItemAt(i);
         const status_t ret = fcRef.EnsureRefIsPrivate();
         if ((ret.IsError())&&(fcRef()))
         {
            ByteBufferRef bufRef = fcRef()->FlattenToByteBuffer();
            MRETURN_ON_ERROR(bufRef);
            MRETURN_ON_ERROR(fcRef.SetFromRefCountableRef(bufRef));
         }
         else MRETURN_ON_ERROR(ret);
      }
      return B_NO_ERROR;
   }
};

class ByteBufferDataArray : public FlatCountableRefDataArray<FlatCountableRef, B_RAW_TYPE>
{
public:
   ByteBufferDataArray()
      : _typeCode(B_RAW_TYPE)
   {
      // empty
   }

   /** Sets our type code.  Typically called after using the default ctor. */
   void SetTypeCode(uint32 tc) {_typeCode = tc;}

   virtual uint32 TemplatedTypeCode() const {return _typeCode;}

   virtual status_t TemplatedUnflatten(DataUnflattener & unflat)
   {
      Clear(false);

      const uint32 numItems = unflat.ReadInt32();
      MRETURN_ON_ERROR(unflat.GetStatus());

      for (uint32 i=0; i<numItems; i++)
      {
         const uint32 readFs = unflat.ReadInt32();
         MRETURN_ON_ERROR(unflat.GetStatus());

         if (readFs > unflat.GetNumBytesAvailable())
         {
            LogTime(MUSCLE_LOG_DEBUG, "ByteBufferDataArray %p:  Item #" UINT32_FORMAT_SPEC "/" UINT32_FORMAT_SPEC " size too large (numBytesAvailable=" UINT32_FORMAT_SPEC ", readFs=" UINT32_FORMAT_SPEC ")\n", this, i, numItems, unflat.GetNumBytesAvailable(), readFs);
            return B_BAD_DATA;  // message size too large for our buffer... corruption?
         }

         FlatCountableRef fcRef(GetByteBufferFromPool(readFs, unflat.GetCurrentReadPointer()));
         MRETURN_ON_ERROR(unflat.SeekRelative(readFs));
         MRETURN_ON_ERROR(fcRef);
         MRETURN_ON_ERROR(AddDataItem(&fcRef, sizeof(fcRef)));
      }
      return unflat.GetStatus();
   }

   static void PrintItemDescription(const OutputPrinter & p, uint32 idx, const FlatCountableRef & fcRef)
   {
      PrintItemPreamble(p, idx);

      FlatCountable * fc = fcRef();
      ByteBuffer temp;
      ByteBuffer * bb = dynamic_cast<ByteBuffer *>(fc);
      if ((bb == NULL)&&(fc)&&(fc->FlattenToByteBuffer(temp).IsOK())) bb = &temp;
      if (bb)
      {
         p.printf("[flattenedSize=" UINT32_FORMAT_SPEC "] ", bb->GetNumBytes());

         const uint32 printBytes = muscleMin(bb->GetNumBytes(), (uint32)10);
         if (printBytes > 0)
         {
            p.putc('[');
            for (uint32 j=0; j<printBytes; j++) p.printf("%02x%s", (bb->GetBuffer())[j], (j<printBytes-1)?" ":"");
            if (bb->GetNumBytes() > 10) p.puts("...");
            p.putc(']');
         }
      }
      else p.puts("[NULL]");

      p.putc('\n');
   }

   virtual void Print(const OutputPrinter & p, uint32) const
   {
      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) PrintItemDescription(p, i, ItemAt(i));
   }

   virtual AbstractDataArrayRef Clone() const;

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      uint32 ret = TypeCode() + GetNumItems();

      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++)
      {
         const FlatCountable * fc = dynamic_cast<const FlatCountable *>(_data[i]());
         if (fc)
         {
            const ByteBuffer * buf = dynamic_cast<const ByteBuffer *>(fc);
            if (buf) ret += (i+1)*buf->CalculateChecksum();
            else
            {
               ByteBuffer temp;
               if (fc->FlattenToByteBuffer(temp).IsOK()) ret += (i+1)*temp.CalculateChecksum();
            }
         }
      }

      return ret;
   }

protected:
   /** Overridden to compare objects instead of merely the pointers to them */
   virtual bool AreContentsEqual(const AbstractDataArray * rhs) const
   {
      const ByteBufferDataArray * brhs = dynamic_cast<const ByteBufferDataArray *>(rhs);
      if (brhs == NULL) return false;
      for (int32 i=GetLastValidIndex(); i>=0; i--) if (CompareFlatCountables(this->ItemAt(i)(), brhs->ItemAt(i)()) == false) return false;
      return true;
   }

private:
   uint32 _typeCode;
};
DECLAREFIELDTYPE(ByteBufferDataArray);

static bool AreMessagePointersDeeplyEqual(const Message * myMsg, const Message * hisMsg)
{
   if ((myMsg != NULL) != (hisMsg != NULL)) return false;
   return myMsg ? (*myMsg == *hisMsg) : true;
}

// gotta draw the line somewhere, or we might blow our stack (175 fits even into a 256B stack, even in non-optimized debug builds)
static const uint32 DELTA_PER_RECURSION       = 2;  // in this implementation, each recursion increases the recursion-count by 2
static const uint32 MAX_MESSAGE_NESTING_DEPTH = (175*DELTA_PER_RECURSION);

class MessageDataArray : public FlatCountableRefDataArray<MessageRef, B_MESSAGE_TYPE>
{
public:
   MessageDataArray() {/* empty */}

   /** For backwards compatibility with older muscle streams */
   virtual bool ShouldWriteNumItems() const {return false;}

   virtual status_t TemplatedUnflatten(DataUnflattener & unflat)
   {
      if (unflat.GetUnflattenRecursionCount() > MAX_MESSAGE_NESTING_DEPTH) return B_RESOURCE_LIMIT;

      Clear(false);

      while(unflat.GetNumBytesAvailable() > 0)
      {
         const uint32 readFS = unflat.ReadInt32();
         MRETURN_ON_ERROR(unflat.GetStatus());

         if (readFS > unflat.GetNumBytesAvailable())
         {
            LogTime(MUSCLE_LOG_DEBUG, "MessageDataArray %p:  Sub-message size too large (numBytesAvailable=" UINT32_FORMAT_SPEC ", readFS=" UINT32_FORMAT_SPEC ")\n", this, unflat.GetNumBytesAvailable(), readFS);
            return B_BAD_DATA;  // message size too large for our buffer... corruption?
         }
         MessageRef nextMsg = GetMessageFromPool();
         MRETURN_ON_ERROR(nextMsg);

         const DataUnflattenerReadLimiter<DataUnflattener> readLimiter(unflat, readFS);
         MRETURN_ON_ERROR(nextMsg()->Unflatten(unflat));
         MRETURN_ON_ERROR(AddDataItem(&nextMsg, sizeof(nextMsg)));
      }
      return unflat.GetStatus();
   }

   static void PrintItemDescription(const OutputPrinter & p, uint32 i, const MessageRef & msgRef, uint32 maxRecurseLevel)
   {
      PrintItemPreamble(p, i);

      const Message * msg = msgRef();
      if (msg)
      {
         char tcbuf[5]; MakePrettyTypeCodeString(msg->what, tcbuf);
         p.printf("[what='%s' (" INT32_FORMAT_SPEC "/0x" XINT32_FORMAT_SPEC "), flattenedSize=" UINT32_FORMAT_SPEC ", numFields=" UINT32_FORMAT_SPEC "]\n", tcbuf, msg->what, msg->what, msg->FlattenedSize(), msg->GetNumNames());

         if (maxRecurseLevel > 0) msg->Print(p.WithIndent(), maxRecurseLevel-1);
      }
      else p.puts("[NULL]\n");
   }

   virtual void Print(const OutputPrinter & p, uint32 maxRecurseLevel) const
   {
      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) PrintItemDescription(p, i, ItemAt(i), maxRecurseLevel);
   }

   virtual AbstractDataArrayRef Clone() const;

   virtual uint32 CalculateChecksum(bool countNonFlattenableFields) const
   {
      uint32 ret = TypeCode() + GetNumItems();

      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++)
      {
         const MessageRef & msg = _data[i];
         if (msg()) ret += (i+1)*msg()->CalculateChecksum(countNonFlattenableFields);
      }
      return ret;
   }

protected:
   /** Overridden to compare objects instead of merely the pointers to them */
   virtual bool AreContentsEqual(const AbstractDataArray * rhs) const
   {
      const MessageDataArray * trhs = dynamic_cast<const MessageDataArray *>(rhs);
      if (trhs == NULL) return false;

      for (int32 i=GetLastValidIndex(); i>=0; i--)
      {
         const Message * myMsg  = this->ItemAt(i)();
         const Message * hisMsg = trhs->ItemAt(i)();
         if (AreMessagePointersDeeplyEqual(myMsg, hisMsg) == false) return false;
      }
      return true;
   }
};
DECLAREFIELDTYPE(MessageDataArray);

// An field of Flattenable objects which are *not* guaranteed to all have the same flattened size.
template <class DataType> class VariableSizeFlatObjectArray : public FixedSizeDataArray<DataType>
{
public:
   VariableSizeFlatObjectArray() {/* empty */}

   virtual uint32 GetItemSize(uint32 index) const {return this->ItemAt(index).FlattenedSize();}
   virtual bool ElementsAreFixedSize() const {return false;}

   virtual void TemplatedFlatten(DataFlattener flat, uint32 maxItemsToFlatten) const
   {
      // Format:  0. number of entries (4 bytes)
      //          1. entry size in bytes (4 bytes)
      //          2. entry data (n bytes)
      //          (repeat 1. and 2. as necessary)
      const uint32 numElements = muscleMin(this->GetNumItems(), maxItemsToFlatten);
      flat.WriteInt32(numElements);
      for (uint32 i=0; i<numElements; i++) flat.WriteFlatWithLengthPrefix(this->ItemAt(i));
   }

   virtual uint32 TemplatedFlattenedSize(uint32 maxItemsToFlatten) const
   {
      const uint32 numItems = muscleMin(maxItemsToFlatten, this->GetNumItems());
      uint32 numBytes = (numItems+1)*sizeof(uint32);  // 1 uint32 for the count, plus 1 per entry for entry-size
      for (uint32 i=0; i<numItems; i++) numBytes += this->ItemAt(i).FlattenedSize();
      return numBytes;
   }

   virtual status_t TemplatedUnflatten(DataUnflattener & unflat)
   {
      if (unflat.GetUnflattenRecursionCount() > MAX_MESSAGE_NESTING_DEPTH) return B_RESOURCE_LIMIT;

      const uint32 numElements = unflat.ReadInt32();
      if (numElements > (unflat.GetNumBytesAvailable()/sizeof(uint32))) return B_BAD_DATA;  // avoid a potential massive memory allocation that can't possibly work anyway

      MRETURN_ON_ERROR(unflat.GetStatus());

      this->Clear(false);
      MRETURN_ON_ERROR(this->_data.EnsureSize(numElements, true));
      return unflat.ReadFlatsWithLengthPrefixes(this->_data.HeadPointer(), numElements);
   }
};

class StringDataArray : public VariableSizeFlatObjectArray<String>
{
public:
   StringDataArray() {/* empty */}

   virtual uint32 TemplatedTypeCode() const {return B_STRING_TYPE;}

   virtual AbstractDataArrayRef Clone() const;

   virtual void Print(const OutputPrinter & p, uint32) const
   {
      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) AddDataItemToString(p, i, ItemAt(i));
   }

   static void AddDataItemToString(const OutputPrinter & p, uint32 i, const String & nextStr)
   {
      PrintItemPreamble(p, i);
      p.printf("[%s]\n", nextStr());
   }

   virtual uint32 CalculateChecksum(bool /*countNonFlattenableFields*/) const
   {
      uint32 ret = TypeCode() + GetNumItems();

      const uint32 numItems = GetNumItems();
      for (uint32 i=0; i<numItems; i++) ret += (i+1)*(_data[i].CalculateChecksum());

      return ret;
   }
};
DECLAREFIELDTYPE(StringDataArray);

void MessageFieldNameIterator :: SkipNonMatchingFieldNames()
{
   // Gotta move ahead until we find the first matching value!
   while((_iter.HasData())&&(_iter.GetValue().TypeCode() != _typeCode)) _iter++;
}

Message & Message :: operator=(const Message & rhs)
{
   TCHECKPOINT;

   if (this != &rhs)
   {
      Clear((rhs._entries.IsEmpty())&&(_entries.GetNumAllocatedItemSlots()>MUSCLE_HASHTABLE_DEFAULT_CAPACITY));  // FogBugz #10274
      what     = rhs.what;
      _entries = rhs._entries;
      for (HashtableIterator<String, MessageField> iter(_entries); iter.HasData(); iter++)
         MPRINT_ON_ERROR("EnsurePrivate()", iter.GetValue().EnsurePrivate());  // a copied Message shouldn't share data
   }
   return *this;
}

MessageRef Message :: CreateMessageTemplate() const
{
   MessageRef ret = GetMessageFromPool(what);
   MRETURN_ON_ERROR(ret);

   for (ConstHashtableIterator<String, MessageField> iter(_entries, HTIT_FLAG_NOREGISTER); iter.HasData(); iter++)
   {
      const String & fn = iter.GetKey();
      const MessageField & mf = iter.GetValue();

      const uint32 numItems = mf.GetNumItems();
      if (mf.IsFlattenable())
      {
         if (mf.TypeCode() == B_MESSAGE_TYPE)
         {
            for (uint32 i=0; i<numItems; i++)
            {
               const Message * m = static_cast<const Message *>(mf.GetItemAtAsRefCountableRef(i)());
               if (m == NULL) return B_BAD_OBJECT;

               MessageRef newSubMsg = m->CreateMessageTemplate();
               MRETURN_ON_ERROR(newSubMsg);
               MRETURN_ON_ERROR(ret()->AddMessage(fn, newSubMsg));
            }
         }
         else if (mf.TypeCode() == B_STRING_TYPE)
         {
            for (uint32 i=0; i<numItems; i++) MRETURN_ON_ERROR(ret()->AddString(fn, GetEmptyString()));
         }
         else if (mf.ElementsAreFixedSize())
         {
            MRETURN_ON_ERROR(ret()->AddData(fn, mf.TypeCode(), NULL, mf.GetNumItems()*mf.GetItemSize(0)));
         }
         else
         {
            // If we got here, it's a non-fixed-size type; we'll do our best to set it to default values
            // but if it's some user-defined type, we may not be able to do that.
            MessageField * newMF = ret()->_entries.PutAndGet(fn, MessageField(mf));
            MRETURN_OOM_ON_NULL(newMF);
            MRETURN_ON_ERROR(newMF->EnsurePrivate());

            ByteBufferRef emptyBuf;  // demand-allocated
            for (int32 i=newMF->GetLastValidIndex(); i>=0; i--)
            {
               const ByteBuffer * optBB = dynamic_cast<const ByteBuffer *>(newMF->GetItemAtAsRefCountableRef(i)());
               if (optBB)
               {
                  if (emptyBuf() == NULL)
                  {
                     emptyBuf = GetByteBufferFromPool(0);
                     MRETURN_ON_ERROR(emptyBuf);
                  }
                  MRETURN_ON_ERROR(newMF->ReplaceDataItem(i, &emptyBuf, sizeof(emptyBuf)));
               }
            }
         }
      }
   }
   return ret;
}

status_t Message :: GetInfo(const String & fieldName, uint32 * type, uint32 * c, bool * fixedSize) const
{
   const MessageField * field = GetMessageField(fieldName, B_ANY_TYPE);
   if (field == NULL) return B_DATA_NOT_FOUND;
   if (type)      *type      = field->TypeCode();
   if (c)         *c         = field->GetNumItems();
   if (fixedSize) *fixedSize = field->ElementsAreFixedSize();
   return B_NO_ERROR;
}

uint32 Message :: GetNumNames(uint32 type) const
{
   if (type == B_ANY_TYPE) return _entries.GetNumItems();

   // oops, gotta count just the entries of the given type
   uint32 total = 0;
   for (ConstHashtableIterator<String, MessageField> iter(_entries, HTIT_FLAG_NOREGISTER); iter.HasData(); iter++) if (iter.GetValue().TypeCode() == type) total++;
   return total;
}

String Message :: ToString(uint32 maxRecurseLevel) const
{
   String s;
   Print(s, maxRecurseLevel);
   return s;
}

void Message :: Print(const OutputPrinter & p, uint32 maxRecurseLevel) const
{
   TCHECKPOINT;

   char prettyTypeCodeBuf[5];
   MakePrettyTypeCodeString(what, prettyTypeCodeBuf);

   p.printf("Message:  what='%s' (" UINT32_FORMAT_SPEC "/0x" XINT32_FORMAT_SPEC "), entryCount=" UINT32_FORMAT_SPEC ", flatSize=" UINT32_FORMAT_SPEC " checksum=" UINT32_FORMAT_SPEC "\n", prettyTypeCodeBuf, what, what, GetNumNames(B_ANY_TYPE), FlattenedSize(), CalculateChecksum());

   for (ConstHashtableIterator<String, MessageField> iter(_entries, HTIT_FLAG_NOREGISTER); iter.HasData(); iter++)
   {
      const MessageField & mf = iter.GetValue();
      const uint32 tc = mf.TypeCode();
      MakePrettyTypeCodeString(tc, prettyTypeCodeBuf);
      p.printf("  Entry: Name=[%s], GetNumItems()=" UINT32_FORMAT_SPEC ", TypeCode()='%s' (" UINT32_FORMAT_SPEC ") flatSize=" UINT32_FORMAT_SPEC " checksum=" UINT32_FORMAT_SPEC "\n", iter.GetKey()(), mf.GetNumItems(), prettyTypeCodeBuf, tc, mf.FlattenedSize(), mf.CalculateChecksum(false));
      mf.Print(p, maxRecurseLevel);
   }
}

// Returns an pointer to a held field of the given type, if it exists.  If (tc) is B_ANY_TYPE, then any type field is acceptable.
MessageField * Message :: GetMessageField(const String & fieldName, uint32 tc)
{
   MessageField * field;
   return (((field = _entries.Get(fieldName)) != NULL)&&((tc == B_ANY_TYPE)||(tc == field->TypeCode()))) ? field : NULL;
}

// Returns a read-only pointer to a held field of the given type, if it exists.  If (tc) is B_ANY_TYPE, then any type field is acceptable.
const MessageField * Message :: GetMessageField(const String & fieldName, uint32 tc) const
{
   const MessageField * field;
   return (((field = _entries.Get(fieldName)) != NULL)&&((tc == B_ANY_TYPE)||(tc == field->TypeCode()))) ? field : NULL;
}

// Called by FindFlat(), which (due to its templated nature) can't access this info directly
const MessageField * Message :: GetMessageFieldAndTypeCode(const String & fieldName, uint32 index, uint32 * retTC) const
{
   const MessageField * mf = _entries.Get(fieldName);
   if ((mf)&&(index < mf->GetNumItems()))
   {
      *retTC = mf->TypeCode();
      return mf;
   }
   return NULL;
}

status_t Message :: GetOrCreateMessageField(const String & fieldName, uint32 tc, MessageField * & retPtr)
{
   retPtr = GetMessageField(fieldName, tc);
   if (retPtr) return B_NO_ERROR;

   // Make sure the problem isn't that there already exists a field, but of the wrong type...
   // If that's the case, we can't create a same-named field of a different type, so fail.
   if (_entries.ContainsKey(fieldName)) return B_TYPE_MISMATCH;

   retPtr = _entries.PutAndGet(fieldName, MessageField(tc));
   MRETURN_OOM_ON_NULL(retPtr);
   return B_NO_ERROR;
}

status_t Message :: Rename(const String & oldFieldName, const String & newFieldName)
{
   if (oldFieldName == newFieldName) return B_NO_ERROR;  // nothing needs to be done in this case

   MessageField temp;
   return (_entries.Remove(oldFieldName, temp).IsOK()) ? _entries.Put(newFieldName, temp) : B_DATA_NOT_FOUND;
}

uint32 Message :: FlattenedSize() const
{
   uint32 numBytes = 3 * sizeof(uint32);  // For the message header:  4 bytes for the protocol revision #, 4 bytes for the number-of-entries field, 4 bytes for what code

   // For each flattenable field: 4 bytes for the name length, name data, 4 bytes for entry type code, 4 bytes for entry data length, entry data
   for (ConstHashtableIterator<String, MessageField> it(_entries, HTIT_FLAG_NOREGISTER); it.HasData(); it++)
   {
      const MessageField & mf = it.GetValue();
      if (mf.IsFlattenable()) numBytes += sizeof(uint32) + it.GetKey().FlattenedSize() + sizeof(uint32) + sizeof(uint32) + mf.FlattenedSize();
   }

   return numBytes;
}

uint32 Message :: CalculateChecksum(bool countNonFlattenableFields) const
{
   uint32 ret = what;

   // Calculate the number of flattenable entries (may be less than the total number of entries!)
   for (ConstHashtableIterator<String, MessageField> it(_entries, HTIT_FLAG_NOREGISTER); it.HasData(); it++)
   {
      // Note that I'm deliberately NOT considering the ordering of the fields when computing the checksum!
      const MessageField & mf = it.GetValue();
      if ((countNonFlattenableFields)||(mf.IsFlattenable()))
      {
         const uint32 fnChk = it.GetKey().CalculateChecksum();
         ret += fnChk;
         if (fnChk == 0) ret++;  // almost-paranoia
         ret += (fnChk*mf.CalculateChecksum(countNonFlattenableFields));  // multiplying by fnChck helps catch when two fields were swapped
      }
   }
   return ret;
}

void Message :: Flatten(DataFlattener flat) const
{
   TCHECKPOINT;

   // Format:  0. Protocol revision number (4 bytes, always set to CURRENT_PROTOCOL_VERSION)
   //          1. 'what' code (4 bytes)
   //          2. Number of entries (4 bytes)
   //          3. Entry name length (4 bytes)
   //          4. Entry name string (flattened String)
   //          5. Entry type code (4 bytes)
   //          6. Entry data length (4 bytes)
   //          7. Entry data (n bytes)
   //          8. loop to 3 as necessary

   flat.WriteInt32(CURRENT_PROTOCOL_VERSION);
   flat.WriteInt32(what);

   // Remember where to write the number-of-entries value (we'll actually write it at the end of this method)
   uint8 * entryCountPtr = flat.GetCurrentWritePointer();
   flat.WriteInt32(0);  // just write a placeholder value for now

   // Write entries
   uint32 numFlattenedEntries = 0;
   for (ConstHashtableIterator<String, MessageField> it(_entries, HTIT_FLAG_NOREGISTER); it.HasData(); it++)
   {
      const MessageField & mf = it.GetValue();
      if (mf.IsFlattenable())
      {
         numFlattenedEntries++;

         flat.WriteFlatWithLengthPrefix(it.GetKey());
         flat.WriteInt32(mf.TypeCode());
         flat.WriteFlatWithLengthPrefix(mf);
      }
   }

   // Write number-of-entries field (now that we know its final value)
   DefaultEndianConverter::Export(numFlattenedEntries, entryCountPtr);
}

bool Message :: BytesMightContainFlattenedMessage(const uint8 * bytes, uint32 numBytes)
{
   if (numBytes < (3*sizeof(uint32))) return false;  // even the smallest flattened Message will have at least three uint32 fields in it

   DataUnflattener unflat(bytes, numBytes);

   const uint32 messageProtocolVersion = unflat.ReadInt32();
   if (muscleInRange(messageProtocolVersion, (uint32)OLDEST_SUPPORTED_PROTOCOL_VERSION, (uint32)CURRENT_PROTOCOL_VERSION) == false) return false;

   (void) unflat.ReadInt32();  // throw away the what-code, we don't care what it is

   const uint32 numEntries         = unflat.ReadInt32();
   const uint32 minBytesPerEntry   = (sizeof(uint32)*3);  // name-length + typecode-length + payload-length
   const uint32 maxPossibleEntries = unflat.GetNumBytesAvailable() / minBytesPerEntry;  // max number of fields that might theoretically be present in (unflat)
   return (numEntries <= maxPossibleEntries);
}

status_t Message :: Unflatten(DataUnflattener & unflat)
{
   TCHECKPOINT;

   const uint32 messageProtocolVersion = unflat.ReadInt32();
   if (muscleInRange(messageProtocolVersion, (uint32)OLDEST_SUPPORTED_PROTOCOL_VERSION, (uint32)CURRENT_PROTOCOL_VERSION) == false)
   {
      LogTime(MUSCLE_LOG_DEBUG, "Message %p:  Unexpected message protocol version " UINT32_FORMAT_SPEC " (maxBytes=" UINT32_FORMAT_SPEC ")\n", this, messageProtocolVersion, unflat.GetMaxNumBytes());
      return B_BAD_DATA;
   }

   const uint32 tempWhat   = unflat.ReadInt32();
   const uint32 numEntries = unflat.ReadInt32();
   MRETURN_ON_ERROR(unflat.GetStatus());

   const uint32 minBytesPerEntry   = (sizeof(uint32)*3);  // name-length + typecode-length + payload-length
   const uint32 maxPossibleEntries = unflat.GetNumBytesAvailable() / minBytesPerEntry;  // max number of fields that might theoretically be present in (unflat)
   if (numEntries > maxPossibleEntries)
   {
      LogTime(MUSCLE_LOG_DEBUG, "Message %p:  Entries-count is larger than the input buffer could possibly represent! (maxBytes=" UINT32_FORMAT_SPEC ", what=" UINT32_FORMAT_SPEC " numEntries=" UINT32_FORMAT_SPEC ", maxPossibleEntries=" UINT32_FORMAT_SPEC ")\n", this, unflat.GetMaxNumBytes(), what, numEntries, maxPossibleEntries);
      return B_BAD_DATA;
   }

   Clear(true);
   MRETURN_ON_ERROR(_entries.EnsureSize(numEntries, true));

   this->what = tempWhat;

   // Read entries
   for (uint32 i=0; i<numEntries; i++)
   {
      String entryName; MRETURN_ON_ERROR(unflat.ReadFlatWithLengthPrefix(entryName));
      const uint32 tc      = unflat.ReadInt32();
      const uint32 eLength = unflat.ReadInt32();
      MRETURN_ON_ERROR(unflat.GetStatus());

      MessageField * nextEntry;
      status_t ret = GetOrCreateMessageField(entryName, tc, nextEntry);
      if (ret.IsError())
      {
         LogTime(MUSCLE_LOG_DEBUG, "Message %p:  Unable to create data field object!  (maxBytes=" UINT32_FORMAT_SPEC ", what=" UINT32_FORMAT_SPEC " i=" UINT32_FORMAT_SPEC "/" UINT32_FORMAT_SPEC " tc=" UINT32_FORMAT_SPEC " entryName=[%s]) [%s]\n", this, unflat.GetMaxNumBytes(), what, i, numEntries, tc, entryName(), ret());
         return ret;
      }

      const DataUnflattenerReadLimiter<DataUnflattener> readLimiter(unflat, eLength);
      if (unflat.ReadFlat(*nextEntry).IsError(ret))
      {
         LogTime(MUSCLE_LOG_DEBUG, "Message %p:  Unable to unflatten data field object!  (maxBytes=" UINT32_FORMAT_SPEC ", what=" UINT32_FORMAT_SPEC " i=" UINT32_FORMAT_SPEC "/" UINT32_FORMAT_SPEC " tc=" UINT32_FORMAT_SPEC " entryName=[%s] eLength=" UINT32_FORMAT_SPEC ") ret=[%s]\n", this, unflat.GetMaxNumBytes(), what, i, numEntries, tc, entryName(), eLength, ret());
         Clear();  // fix for occasional crash bug; we were deleting nextEntry here, *and* in the destructor!
         return ret;
      }
   }
   return unflat.GetStatus();
}

status_t Message :: AddFlatAux(const String & fieldName, const FlatCountableRef & ref, uint32 tc, bool prepend)
{
   if (ref() == NULL) return B_BAD_ARGUMENT;

   MessageField * field;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, tc, field));
   return prepend ? field->PrependDataItem(&ref, sizeof(ref)) : field->AddDataItem(&ref, sizeof(ref));
}

status_t Message :: AddString(const String & fieldName, const String & val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_STRING_TYPE, mf));
   return mf->AddDataItem(&val, sizeof(val));
}

status_t Message :: AddInt8(const String & fieldName, int8 val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_INT8_TYPE, mf));
   return mf->AddDataItem(&val, sizeof(val));
}

status_t Message :: AddInt16(const String & fieldName, int16 val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_INT16_TYPE, mf));
   return mf->AddDataItem(&val, sizeof(val));
}

status_t Message :: AddInt32(const String & fieldName, int32 val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_INT32_TYPE, mf));
   return mf->AddDataItem(&val, sizeof(val));
}

status_t Message :: AddInt64(const String & fieldName, int64 val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_INT64_TYPE, mf));
   return mf->AddDataItem(&val, sizeof(val));
}

status_t Message :: AddBool(const String & fieldName, bool val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_BOOL_TYPE, mf));
   return mf->AddDataItem(&val, sizeof(val));
}

status_t Message :: AddFloat(const String & fieldName, float val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_FLOAT_TYPE, mf));
   return mf->AddDataItem(&val, sizeof(val));
}

status_t Message :: AddDouble(const String & fieldName, double val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_DOUBLE_TYPE, mf));
   return mf->AddDataItem(&val, sizeof(val));
}

status_t Message :: AddPointer(const String & fieldName, const void * ptr)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_POINTER_TYPE, mf));
   return mf->AddDataItem(&ptr, sizeof(ptr));
}

status_t Message :: AddPoint(const String & fieldName, const Point & point)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_POINT_TYPE, mf));
   return mf->AddDataItem(&point, sizeof(point));
}

status_t Message :: AddRect(const String & fieldName, const Rect & rect)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_RECT_TYPE, mf));
   return mf->AddDataItem(&rect, sizeof(rect));
}

status_t Message :: AddTag(const String & fieldName, const RefCountableRef & tag)
{
   if (tag() == NULL) return B_BAD_ARGUMENT;

   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_TAG_TYPE, mf));
   return mf->AddDataItem(&tag, sizeof(tag));
}

status_t Message :: AddMessage(const String & fieldName, const MessageRef & ref)
{
   if (ref() == NULL) return B_BAD_ARGUMENT;

   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_MESSAGE_TYPE, mf));
   return mf->AddDataItem(&ref, sizeof(ref));
}

status_t Message :: AddFlat(const String & fieldName, const FlatCountableRef & ref)
{
   FlatCountable * fc = ref();
   if (fc)
   {
      const uint32 tc = fc->TypeCode();
      switch(tc)
      {
         case B_STRING_TYPE:  return B_TYPE_MISMATCH;  // sorry, can't do that (Strings aren't FlatCountables)
         case B_POINT_TYPE:   return B_TYPE_MISMATCH;  // sorry, can't do that (Points aren't FlatCountables)
         case B_RECT_TYPE:    return B_TYPE_MISMATCH;  // sorry, can't do that (Rects aren't FlatCountables)
         case B_MESSAGE_TYPE: return AddMessage(fieldName, ref.DowncastTo<MessageRef>());
         default:             return AddFlatAux(fieldName, ref, tc, false);
      }
   }
   return B_BAD_ARGUMENT;
}

uint32 Message :: GetElementSize(uint32 type)
{
   switch(type)
   {
      case B_BOOL_TYPE:    return sizeof(bool);
      case B_DOUBLE_TYPE:  return sizeof(double);
      case B_POINTER_TYPE: return sizeof(void *);
      case B_POINT_TYPE:   return sizeof(Point);
      case B_RECT_TYPE:    return sizeof(Rect);
      case B_FLOAT_TYPE:   return sizeof(float);
      case B_INT64_TYPE:   return sizeof(int64);
      case B_INT32_TYPE:   return sizeof(int32);
      case B_INT16_TYPE:   return sizeof(int16);
      case B_INT8_TYPE:    return sizeof(int8);
      case B_MESSAGE_TYPE: return sizeof(MessageRef);
      case B_STRING_TYPE:  return sizeof(String);
      default:             return 0;
   }
}

status_t Message :: AddDataAux(const String & fieldName, const void * data, uint32 numBytes, uint32 tc, bool prepend)
{
   if (numBytes == 0) return B_BAD_ARGUMENT;   // can't add 0 bytes, that's silly

   if (tc == B_STRING_TYPE)
   {
      const String temp((const char *)data);  // kept separate to avoid gcc optimizer bug (otherwise -O3 crashes here)
      return prepend ? PrependString(fieldName, temp) : AddString(fieldName, temp);
   }

   // for primitive types, we do this:
   bool isVariableSize = false;
   uint32 elementSize = GetElementSize(tc);
   if (elementSize == 0)
   {
       // element size of zero indicates a variable-sized data item; we will use a ByteBuffer to hold it.
       isVariableSize = true;
       elementSize    = numBytes;
   }
   if (numBytes % elementSize) return B_BAD_ARGUMENT;  // Can't add half an element, silly!

   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, tc, mf));

   const uint32 numElements = numBytes/elementSize;
   const uint8 * dataBuf = (const uint8 *) data;
   for (uint32 i=0; i<numElements; i++)
   {
      FlatCountableRef fcRef;
      const void * dataToAdd = dataBuf ? &dataBuf[i*elementSize] : NULL;
      uint32 addSize = elementSize;
      if (isVariableSize)
      {
         ByteBufferRef bufRef = GetByteBufferFromPool(elementSize, (const uint8 *)dataToAdd);
         MRETURN_ON_ERROR(bufRef);

         fcRef = bufRef;
         dataToAdd = &fcRef;
         addSize = sizeof(fcRef);
      }

      const status_t ret = prepend ? mf->PrependDataItem(dataToAdd, addSize) : mf->AddDataItem(dataToAdd, addSize);
      if ((ret.IsError())&&(mf->GetNumItems() == 0)) (void) RemoveName(fieldName);  // don't leave a zero-length MessageField hanging around
      MRETURN_ON_ERROR(ret);
   }
   return B_NO_ERROR;
}

void Message :: SortDataInField(const String & fieldName, uint32 from, uint32 to)
{
   MessageField * e = GetMessageField(fieldName, B_ANY_TYPE);
   if (e) e->Sort(from, to);
}

void * Message :: GetPointerToNormalizedFieldData(const String & fieldName, uint32 * retNumItems, uint32 typeCode)
{
   MessageField * e = GetMessageField(fieldName, typeCode);
   if (e)
   {
      e->Normalize();

      const void * ptr = NULL;
      if (e->FindDataItem(0, &ptr).IsOK())  // must be called AFTER e->Normalize()
      {
         if (retNumItems) *retNumItems = e->GetNumItems();
         return const_cast<void *>(ptr);
      }
   }
   return NULL;
}

status_t Message :: EnsureFieldIsPrivate(const String & fieldName)
{
   MessageField * mf = GetMessageField(fieldName, B_ANY_TYPE);
   return mf ? mf->EnsurePrivate() : B_DATA_NOT_FOUND;
}

status_t Message :: RemoveData(const String & fieldName, uint32 index)
{
   MessageField * mf = GetMessageField(fieldName, B_ANY_TYPE);
   if (mf)
   {
      const status_t ret = mf->RemoveDataItem(index);
      return mf->IsEmpty() ? RemoveName(fieldName) : ret;
   }
   else return B_DATA_NOT_FOUND;
}

status_t Message :: RemoveLastData(const String & fieldName)
{
   const uint32 numValsInName = GetNumValuesInName(fieldName);
   return (numValsInName > 0) ? RemoveData(fieldName, numValsInName-1) : B_DATA_NOT_FOUND;
}

status_t Message :: FindString(const String & fieldName, uint32 index, const char * & setMe) const
{
   const MessageField * mf = GetMessageField(fieldName, B_STRING_TYPE);
   if ((mf)&&(index < mf->GetNumItems()))
   {
      setMe = mf->GetItemAtAsString(index)();
      return B_NO_ERROR;
   }
   else return B_DATA_NOT_FOUND;
}

status_t Message :: FindString(const String & fieldName, uint32 index, const String ** setMe) const
{
   const MessageField * mf = GetMessageField(fieldName, B_STRING_TYPE);
   if ((mf)&&(index < mf->GetNumItems()))
   {
      *setMe = &mf->GetItemAtAsString(index);
      return B_NO_ERROR;
   }
   else return B_DATA_NOT_FOUND;
}

status_t Message :: FindString(const String & fieldName, uint32 index, String & str) const
{
   const MessageField * mf = GetMessageField(fieldName, B_STRING_TYPE);
   if ((mf)&&(index < mf->GetNumItems()))
   {
      str = mf->GetItemAtAsString(index);
      return B_NO_ERROR;
   }
   else return B_DATA_NOT_FOUND;
}

const uint8 * Message :: FindFlatAux(const MessageField * mf, uint32 index, uint32 & retNumBytes, const FlatCountable ** optRetFCPtr) const
{
   if (optRetFCPtr) *optRetFCPtr = NULL;
   if (index >= mf->GetNumItems()) return NULL;

   RefCountableRef rcRef = mf->GetItemAtAsRefCountableRef(index);
   const ByteBuffer * bb = dynamic_cast<const ByteBuffer *>(rcRef());

   if (bb)
   {
      retNumBytes = bb->GetNumBytes();
      return bb->GetBuffer();
   }
   else
   {
      FlatCountable * fc = dynamic_cast<FlatCountable *>(rcRef());
      if (fc)
      {
         if (optRetFCPtr) (*optRetFCPtr) = fc;
         return NULL;
      }
   }

   const void * data = NULL;
   const status_t ret = mf->FindDataItem(index, &data);
   if (ret.IsOK())
   {
      retNumBytes = mf->GetItemSize(index);
      return (const uint8 *)data;
   }
   else return NULL;
}

status_t Message :: FindFlat(const String & fieldName, uint32 index, ConstFlatCountableRef & ref) const
{
   FlatCountableRef fcRef;
   MRETURN_ON_ERROR(FindFlat(fieldName, index, fcRef));
   ref = AddConstToRef(fcRef);
   return B_NO_ERROR;
}

status_t Message :: FindFlat(const String & fieldName, uint32 index, FlatCountableRef & ref) const
{
   TCHECKPOINT;

   const MessageField * mf = GetMessageField(fieldName, B_ANY_TYPE);
   if ((mf)&&(index < mf->GetNumItems()))
   {
      RefCountableRef rcRef = mf->GetItemAtAsRefCountableRef(index);
      const status_t r = ref.SetFromRefCountableRef(rcRef);
      return ref() ? B_NO_ERROR : (r|B_TYPE_MISMATCH);
   }
   else return B_DATA_NOT_FOUND;
}

status_t Message :: FindData(const String & fieldName, uint32 tc, uint32 index, const void ** data, uint32 * setSize) const
{
   TCHECKPOINT;

   const MessageField * field = GetMessageField(fieldName, tc);
   if (field == NULL) return B_DATA_NOT_FOUND;

   MRETURN_ON_ERROR(field->FindDataItem(index, data));

   switch(tc)
   {
      case B_STRING_TYPE:
      {
         const String * str = (const String *) (*data);
         *data = str->Cstr();
         if (setSize) *setSize = str->FlattenedSize();
      }
      break;

      case B_ANY_TYPE:
         return (field->TypeCode() == B_ANY_TYPE) ? B_BAD_OBJECT : FindData(fieldName, field->TypeCode(), index, data, setSize);
      break;

      default:
      {
         const uint32 es = GetElementSize(tc);
         if (es > 0)
         {
            if (setSize) *setSize = es;
         }
         else
         {
            // But for user-generated types, we need to get a pointer to the actual data, not just the ref
            const FlatCountableRef * fcRef = (const FlatCountableRef *)(*data);
            const ByteBuffer * buf = dynamic_cast<ByteBuffer *>(fcRef->GetItemPointer());
            if (buf)
            {
               const void * b = buf->GetBuffer();
               if (b)
               {
                  *data = b;
                  if (setSize) *setSize = buf->GetNumBytes();
                  return B_NO_ERROR;
               }
            }
            return B_TYPE_MISMATCH;
         }
      }
      break;
   }

   return B_NO_ERROR;
}

status_t Message :: FindDataItemAux(const String & fieldName, uint32 index, uint32 tc, void * setValue, uint32 valueSize) const
{
   const MessageField * field = GetMessageField(fieldName, tc);
   if (field == NULL) return B_DATA_NOT_FOUND;

   const void * addressOfValue;
   MRETURN_ON_ERROR(field->FindDataItem(index, &addressOfValue));
   memcpy(setValue, addressOfValue, valueSize);
   return B_NO_ERROR;
}

status_t Message :: FindPoint(const String & fieldName, uint32 index, Point & point) const
{
   const MessageField * mf = GetMessageField(fieldName, B_POINT_TYPE);
   if ((mf)&&(index < mf->GetNumItems()))
   {
      point = mf->GetItemAtAsPoint(index);
      return B_NO_ERROR;
   }
   else return B_DATA_NOT_FOUND;
}

status_t Message :: FindRect(const String & fieldName, uint32 index, Rect & rect) const
{
   const MessageField * mf = GetMessageField(fieldName, B_RECT_TYPE);
   if ((mf)&&(index < mf->GetNumItems()))
   {
      rect = mf->GetItemAtAsRect(index);
      return B_NO_ERROR;
   }
   else return B_DATA_NOT_FOUND;
}

status_t Message :: FindTag(const String & fieldName, uint32 index, RefCountableRef & tag) const
{
   const MessageField * mf = GetMessageField(fieldName, B_TAG_TYPE);
   if ((mf)&&(index < mf->GetNumItems()))
   {
      tag = mf->GetItemAtAsRefCountableRef(index);
      return B_NO_ERROR;
   }
   else return B_DATA_NOT_FOUND;
}

status_t Message :: FindTag(const String & fieldName, uint32 index, ConstRefCountableRef & tag) const
{
   RefCountableRef rcRef;
   MRETURN_ON_ERROR(FindTag(fieldName, index, rcRef));
   tag = std_move_if_available(rcRef);
   return B_NO_ERROR;
}

status_t Message :: FindMessage(const String & fieldName, uint32 index, Message & msg) const
{
   MessageRef msgRef;
   MRETURN_ON_ERROR(FindMessage(fieldName, index, msgRef));

   const Message * m = msgRef();
   if (m)
   {
      msg = *m;
      return B_NO_ERROR;
   }
   else return B_BAD_OBJECT;
}

status_t Message :: FindMessage(const String & fieldName, uint32 index, ConstMessageRef & ref) const
{
   MessageRef mRef;
   MRETURN_ON_ERROR(FindMessage(fieldName, index, mRef));

   ref = std_move_if_available(mRef);
   return B_NO_ERROR;
}

status_t Message :: FindMessage(const String & fieldName, uint32 index, MessageRef & ref) const
{
   const MessageField * mf = GetMessageField(fieldName, B_MESSAGE_TYPE);
   if ((mf)&&(index < mf->GetNumItems()))
   {
      RefCountableRef rcRef = mf->GetItemAtAsRefCountableRef(index);
      if (rcRef())
      {
         const status_t r = ref.SetFromRefCountableRef(rcRef);
         return ref() ? B_NO_ERROR : (r|B_TYPE_MISMATCH);
      }
      else return B_BAD_OBJECT;
   }
   else return B_DATA_NOT_FOUND;
}

status_t Message :: FindDataPointer(const String & fieldName, uint32 tc, uint32 index, void ** data, uint32 * setSize) const
{
   const void * dataLoc = NULL;
   MRETURN_ON_ERROR(FindData(fieldName, tc, index, &dataLoc, setSize));

   *data = (void *) dataLoc;  // breaks const correctness, but oh well
   return B_NO_ERROR;
}

status_t Message :: ReplaceString(bool okayToAdd, const String & fieldName, uint32 index, const String & string)
{
   MessageField * field = GetMessageField(fieldName, B_STRING_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddString(fieldName, string);
   return field ? field->ReplaceDataItem(index, &string, sizeof(string)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplaceFlatAux(bool okayToAdd, const String & fieldName, uint32 index, const FlatCountableRef & ref, uint32 tc)
{
   if (ref() == NULL) return B_BAD_ARGUMENT;

   MessageField * field = GetMessageField(fieldName, tc);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddFlatAux(fieldName, ref, tc, false);
   return field ? field->ReplaceDataItem(index, &ref, sizeof(ref)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplaceInt8(bool okayToAdd, const String & fieldName, uint32 index, int8 val)
{
   MessageField * field = GetMessageField(fieldName, B_INT8_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddInt8(fieldName, val);
   return field ? field->ReplaceDataItem(index, &val, sizeof(val)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplaceInt16(bool okayToAdd, const String & fieldName, uint32 index, int16 val)
{
   MessageField * field = GetMessageField(fieldName, B_INT16_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddInt16(fieldName, val);
   return field ? field->ReplaceDataItem(index, &val, sizeof(val)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplaceInt32(bool okayToAdd, const String & fieldName, uint32 index, int32 val)
{
   MessageField * field = GetMessageField(fieldName, B_INT32_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddInt32(fieldName, val);
   return field ? field->ReplaceDataItem(index, &val, sizeof(val)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplaceInt64(bool okayToAdd, const String & fieldName, uint32 index, int64 val)
{
   MessageField * field = GetMessageField(fieldName, B_INT64_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddInt64(fieldName, val);
   return field ? field->ReplaceDataItem(index, &val, sizeof(val)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplaceBool(bool okayToAdd, const String & fieldName, uint32 index, bool val)
{
   MessageField * field = GetMessageField(fieldName, B_BOOL_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddBool(fieldName, val);
   return field ? field->ReplaceDataItem(index, &val, sizeof(val)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplaceFloat(bool okayToAdd, const String & fieldName, uint32 index, float val)
{
   MessageField * field = GetMessageField(fieldName, B_FLOAT_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddFloat(fieldName, val);
   return field ? field->ReplaceDataItem(index, &val, sizeof(val)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplaceDouble(bool okayToAdd, const String & fieldName, uint32 index, double val)
{
   MessageField * field = GetMessageField(fieldName, B_DOUBLE_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddDouble(fieldName, val);
   return field ? field->ReplaceDataItem(index, &val, sizeof(val)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplacePointer(bool okayToAdd, const String & fieldName, uint32 index, const void * ptr)
{
   MessageField * field = GetMessageField(fieldName, B_POINTER_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddPointer(fieldName, ptr);
   return field ? field->ReplaceDataItem(index, &ptr, sizeof(ptr)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplacePoint(bool okayToAdd, const String & fieldName, uint32 index, const Point &point)
{
   MessageField * field = GetMessageField(fieldName, B_POINT_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddPoint(fieldName, point);
   return field ? field->ReplaceDataItem(index, &point, sizeof(point)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplaceRect(bool okayToAdd, const String & fieldName, uint32 index, const Rect &rect)
{
   MessageField * field = GetMessageField(fieldName, B_RECT_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddRect(fieldName, rect);
   return field ? field->ReplaceDataItem(index, &rect, sizeof(rect)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplaceTag(bool okayToAdd, const String & fieldName, uint32 index, const RefCountableRef & tag)
{
   if (tag() == NULL) return B_BAD_ARGUMENT;
   MessageField * field = GetMessageField(fieldName, B_TAG_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddTag(fieldName, tag);
   return field ? field->ReplaceDataItem(index, &tag, sizeof(tag)) : B_DATA_NOT_FOUND;
}

status_t Message :: ReplaceMessage(bool okayToAdd, const String & fieldName, uint32 index, const MessageRef & msgRef)
{
   if (msgRef() == NULL) return B_BAD_ARGUMENT;
   MessageField * field = GetMessageField(fieldName, B_MESSAGE_TYPE);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddMessage(fieldName, msgRef);
   if (field) return field->ReplaceDataItem(index, &msgRef, sizeof(msgRef));
   return B_DATA_NOT_FOUND;
}

status_t Message :: ReplaceFlat(bool okayToAdd, const String & fieldName, uint32 index, const FlatCountableRef & fcRef)
{
   const FlatCountable * fc = fcRef();
   if (fc)
   {
      const uint32 tc = fc->TypeCode();
      MessageField * field = GetMessageField(fieldName, tc);
      if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddFlat(fieldName, fcRef);
      if (field)
      {
         switch(tc)
         {
            case B_MESSAGE_TYPE:
               return (dynamic_cast<const Message *>(fc)) ? ReplaceMessage(okayToAdd, fieldName, index, fcRef.DowncastTo<MessageRef>()) : B_TYPE_MISMATCH;

            default:
               if (GetElementSize(tc) == 0) return field->ReplaceFlatCountableDataItem(index, fcRef);
            break;
         }
      }
   }
   return B_BAD_ARGUMENT;
}

status_t Message :: ReplaceData(bool okayToAdd, const String & fieldName, uint32 type, uint32 index, const void * data, uint32 numBytes)
{
   TCHECKPOINT;

   if (type == B_STRING_TYPE)
   {
      String temp((const char *)data);  // temp to avoid gcc optimizer bug
      return ReplaceString(okayToAdd, fieldName, index, temp);
   }
   MessageField * field = GetMessageField(fieldName, type);
   if ((okayToAdd)&&((field == NULL)||(index >= field->GetNumItems()))) return AddDataAux(fieldName, data, numBytes, type, false);
   if (field == NULL) return B_DATA_NOT_FOUND;

   // for primitive types, we do this:
   bool isVariableSize = false;
   uint32 elementSize = GetElementSize(type);
   if (elementSize == 0)
   {
      // zero indicates a variable-sized data item
      isVariableSize = true;
      elementSize = numBytes;
      if (elementSize == 0) return B_TYPE_MISMATCH;
   }

   if (numBytes % elementSize) return B_BAD_ARGUMENT;  // Can't add half an element, silly!
   const uint32 numElements = numBytes / elementSize;
   const uint8 * dataBuf = (const uint8 *) data;
   for (uint32 i=index; i<index+numElements; i++)
   {
      FlatCountableRef fcRef;
      const void * dataToAdd = &dataBuf[(i-index)*elementSize];
      uint32 addSize = elementSize;
      if (isVariableSize)
      {
         fcRef = GetByteBufferFromPool(elementSize, (const uint8 *)dataToAdd);
         MRETURN_ON_ERROR(fcRef);

         dataToAdd = &fcRef;
         addSize = sizeof(fcRef);
      }

      MRETURN_ON_ERROR(field->ReplaceDataItem(i, dataToAdd, addSize));
   }
   return B_NO_ERROR;
}

uint32 Message :: GetNumValuesInName(const String & fieldName, uint32 type) const
{
   const MessageField * field = GetMessageField(fieldName, type);
   return field ? field->GetNumItems() : 0;
}

uint32 Message :: GetFieldTypeForName(const String & fieldName, uint32 defaultTypeCode) const
{
   const MessageField * field = GetMessageField(fieldName, B_ANY_TYPE);
   return field ? field->TypeCode() : defaultTypeCode;
}

status_t Message :: CopyName(const String & oldFieldName, Message & copyTo, const String & newFieldName) const
{
   if ((this == &copyTo)&&(oldFieldName == newFieldName)) return B_NO_ERROR;  // already done!

   const MessageField * mf = GetMessageField(oldFieldName, B_ANY_TYPE);
   MessageField * newMF = mf ? copyTo._entries.PutAndGet(newFieldName, *mf) : NULL;
   return newMF ? newMF->EnsurePrivate() : B_DATA_NOT_FOUND;
}

status_t Message :: ShareName(const String & oldFieldName, Message & shareTo, const String & newFieldName) const
{
   if ((this == &shareTo)&&(oldFieldName == newFieldName)) return B_NO_ERROR;  // already done!

   const MessageField * mf = GetMessageField(oldFieldName, B_ANY_TYPE);
   if (mf == NULL) return B_DATA_NOT_FOUND;

   // for non-array fields I'm falling back to copying rather than forcing a const violation
   return mf->HasArray() ? shareTo._entries.Put(newFieldName, *mf) : CopyName(oldFieldName, shareTo, newFieldName);
}

status_t Message :: MoveName(const String & oldFieldName, Message & moveTo, const String & newFieldName)
{
   if ((this == &moveTo)&&(oldFieldName == newFieldName)) return B_NO_ERROR;  // already done!

   const MessageField * mf = GetMessageField(oldFieldName, B_ANY_TYPE);
   if (mf == NULL) return B_DATA_NOT_FOUND;

   MRETURN_ON_ERROR(moveTo._entries.Put(newFieldName, *mf));
   return _entries.Remove(oldFieldName);
}

status_t Message :: SwapName(const String & fieldName, Message & swapWith)
{
   return _entries.SwapWithTable(fieldName, swapWith._entries);
}

status_t Message :: PrependString(const String & fieldName, const String & val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_STRING_TYPE, mf));
   return mf->PrependDataItem(&val, sizeof(val));
}

status_t Message :: PrependInt8(const String & fieldName, int8 val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_INT8_TYPE, mf));
   return mf->PrependDataItem(&val, sizeof(val));
}

status_t Message :: PrependInt16(const String & fieldName, int16 val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_INT16_TYPE, mf));
   return mf->PrependDataItem(&val, sizeof(val));
}

status_t Message :: PrependInt32(const String & fieldName, int32 val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_INT32_TYPE, mf));
   return mf->PrependDataItem(&val, sizeof(val));
}

status_t Message :: PrependInt64(const String & fieldName, int64 val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_INT64_TYPE, mf));
   return mf->PrependDataItem(&val, sizeof(val));
}

status_t Message :: PrependBool(const String & fieldName, bool val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_BOOL_TYPE, mf));
   return mf->PrependDataItem(&val, sizeof(val));
}

status_t Message :: PrependFloat(const String & fieldName, float val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_FLOAT_TYPE, mf));
   return mf->PrependDataItem(&val, sizeof(val));
}

status_t Message :: PrependDouble(const String & fieldName, double val)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_DOUBLE_TYPE, mf));
   return mf->PrependDataItem(&val, sizeof(val));
}

status_t Message :: PrependPointer(const String & fieldName, const void * ptr)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_POINTER_TYPE, mf));
   return mf->PrependDataItem(&ptr, sizeof(ptr));
}

status_t Message :: PrependPoint(const String & fieldName, const Point & point)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_POINT_TYPE, mf));
   return mf->PrependDataItem(&point, sizeof(point));
}

status_t Message :: PrependRect(const String & fieldName, const Rect & rect)
{
   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_RECT_TYPE, mf));
   return mf->PrependDataItem(&rect, sizeof(rect));
}

status_t Message :: PrependTag(const String & fieldName, const RefCountableRef & tag)
{
   if (tag() == NULL) return B_BAD_ARGUMENT;

   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_TAG_TYPE, mf));
   return mf->PrependDataItem(&tag, sizeof(tag));
}

status_t Message :: PrependMessage(const String & fieldName, const MessageRef & ref)
{
   if (ref() == NULL) return B_BAD_ARGUMENT;

   MessageField * mf;
   MRETURN_ON_ERROR(GetOrCreateMessageField(fieldName, B_MESSAGE_TYPE, mf));
   return mf->PrependDataItem(&ref, sizeof(ref));
}

status_t Message :: PrependFlat(const String & fieldName, const FlatCountableRef & fcRef)
{
   FlatCountable * fc = fcRef();
   if (fc)
   {
      const uint32 tc = fc->TypeCode();
      switch(tc)
      {
         case B_STRING_TYPE:  return B_TYPE_MISMATCH;  // sorry, can't do that (Strings aren't FlatCountables)
         case B_POINT_TYPE:   return B_TYPE_MISMATCH;  // sorry, can't do that (Points aren't FlatCountables)
         case B_RECT_TYPE:    return B_TYPE_MISMATCH;  // sorry, can't do that (Rects aren't FlatCountables)
         case B_MESSAGE_TYPE: return PrependMessage(fieldName, fcRef.DowncastTo<MessageRef>());
         default:             return AddFlatAux(fieldName, fcRef, tc, true);
      }
   }
   return B_BAD_ARGUMENT;
}

status_t Message :: CopyFromImplementation(const Flattenable & copyFrom)
{
   const Message * cMsg = dynamic_cast<const Message *>(&copyFrom);
   if (cMsg)
   {
      *this = *cMsg;
      return B_NO_ERROR;
   }
   else return FlatCountable::CopyFromImplementation(copyFrom);
}

bool Message :: operator == (const Message & rhs) const
{
   return ((this == &rhs)||((what == rhs.what)&&(GetNumNames() == rhs.GetNumNames())&&(FieldsAreSubsetOf(rhs, true))));
}

// There's probably a more useful way to sort Messages, e.g. compare their field names alphabetically or something.
// However I am trying to avoid anything that requires a memory-allocation or lots of execution time, so this will do for now
bool Message :: operator < (const Message & rhs) const
{
   if (what < rhs.what) return true;
   if (what > rhs.what) return false;

   const uint32 myNamesCount  = GetNumNames();
   const uint32 hisNamesCount = rhs.GetNumNames();
   if (myNamesCount < hisNamesCount) return true;
   if (myNamesCount > hisNamesCount) return false;

   return (FlattenedSize() < rhs.FlattenedSize());
}

bool Message :: FieldsAreSubsetOf(const Message & rhs, bool compareContents) const
{
   TCHECKPOINT;

   // Returns true iff every one of our fields has a like-named, liked-typed, equal-length field in (rhs).
   for (ConstHashtableIterator<String, MessageField> iter(_entries, HTIT_FLAG_NOREGISTER); iter.HasData(); iter++)
   {
      const MessageField * hisNextValue = rhs._entries.Get(iter.GetKey());
      if ((hisNextValue == NULL)||(iter.GetValue().IsEqualTo(*hisNextValue, compareContents) == false)) return false;
   }
   return true;
}

bool Message :: AreFieldsEqual(const Message & hisMsg, const String & myFieldName, const String & hisFieldName, bool compareFieldContents) const
{
   const MessageField *  myField = _entries.Get(myFieldName);
   const MessageField * hisField = hisMsg._entries.Get(hisFieldName);
   if ((myField == NULL)&&(hisField == NULL)) return true;     // both are equally absent!
   if ((myField != NULL) != (hisField != NULL)) return false;  // only one field exists
   return myField->IsEqualTo(*hisField, compareFieldContents); // If we got here, we know both (myField) and (hisField) are non-NULL
}

void Message :: SwapContents(Message & swapWith) MUSCLE_NOEXCEPT
{
   muscleSwap(what, swapWith.what);
   _entries.SwapContents(swapWith._entries);
}

uint64 Message :: TemplateHashCode64() const
{
   uint32 count = 0;
   const uint64 ret = TemplateHashCode64Aux(count);
   return ret ? ret : 1;  // semi-paranoia -- I want to use zero as a guard-value, so this will ensure a real Message never ever returns 0
}

uint64 Message :: TemplateHashCode64Aux(uint32 & count) const
{
   uint64 sum = 0;
   for (ConstHashtableIterator<String, MessageField> iter(_entries, HTIT_FLAG_NOREGISTER); iter.HasData(); iter++)
   {
      const MessageField & mf = iter.GetValue();
      if (mf.IsFlattenable())
      {
         ++count;

         const String & fn = iter.GetKey();
         sum += (count*(fn.HashCode64() + mf.TemplatedHashCode64()));
         if (mf.TypeCode() == B_MESSAGE_TYPE)
         {
            ConstMessageRef subMsg;
            for (uint32 i=0; FindMessage(fn, i, subMsg).IsOK(); i++) sum += subMsg()->TemplateHashCode64Aux(count);
         }
      }
   }
   return sum;
}

uint32 Message :: TemplatedFlattenedSize(const Message & templateMsg) const
{
   uint32 numBytes = sizeof(uint32);  // For the what-code
   for (ConstHashtableIterator<String, MessageField> iter(templateMsg._entries, HTIT_FLAG_NOREGISTER); iter.HasData(); iter++)
   {
      const MessageField & mf = iter.GetValue();
      if (mf.IsFlattenable())
      {
         const MessageField * payloadField = _entries.Get(iter.GetKey());
         numBytes += mf.TemplatedFlattenedSize(((payloadField)&&(payloadField->TypeCode() == mf.TypeCode())) ? payloadField : NULL);
      }
   }
   return numBytes;
}

void Message :: TemplatedFlatten(const Message & templateMsg, DataFlattener flat) const
{
   flat.WriteInt32(what);

   uint8 * buf    = flat.GetCurrentWritePointer();
   uint8 * outPtr = buf;
   for (ConstHashtableIterator<String, MessageField> iter(templateMsg._entries, HTIT_FLAG_NOREGISTER); iter.HasData(); iter++)
   {
      const MessageField & mf = iter.GetValue();
      if (mf.IsFlattenable())
      {
         const MessageField * payloadField = _entries.Get(iter.GetKey());
         mf.TemplatedFlatten(((payloadField)&&(payloadField->TypeCode() == mf.TypeCode())) ? payloadField : NULL, outPtr);  // mf.TemplatedFlatten() increases (outPtr) on each call
      }
   }

   (void) flat.SeekRelative((uint32)(outPtr-buf));  // so that (flat)'s destructor will understand that mf.TemplatedFlatten() actually did write to the end of the expected buffer
}

status_t Message :: TemplatedUnflatten(const Message & templateMsg, DataUnflattener & unflat)
{
   if (&templateMsg == this)
   {
      LogTime(MUSCLE_LOG_ERROR, "TemplatedUnflatten:  Can't unflatten a Message using itself as its own template!\n");
      return B_BAD_DATA;
   }

   Clear();

   what = unflat.ReadInt32();
   MRETURN_ON_ERROR(unflat.GetStatus());

   for (ConstHashtableIterator<String, MessageField> iter(templateMsg._entries, HTIT_FLAG_NOREGISTER); iter.HasData(); iter++)
   {
      const MessageField & mf = iter.GetValue();
      if (mf.IsFlattenable())
      {
         const status_t ret = mf.TemplatedUnflatten(*this, iter.GetKey(), unflat);
         if (ret.IsError())
         {
            LogTime(MUSCLE_LOG_DEBUG, "TemplatedUnflatten:  Error unflattening field [%s] [%s]\n", iter.GetKey()(), ret());
            return ret;
         }
      }
   }
   return B_NO_ERROR;
}

#define CONSTRUCT_DATA_TYPE(TheType) {(void) new (_union._data) TheType();}  // NOLINT
#define  DESTRUCT_DATA_TYPE(TheType) {TheType * MUSCLE_MAY_ALIAS p = reinterpret_cast<TheType *>(_union._data); p->~TheType();}  // NOLINT

void MessageField :: ChangeType(uint8 newType)
{
   if (newType != _dataType)
   {
      switch(_dataType)
      {
         case DATA_TYPE_POINT:  DESTRUCT_DATA_TYPE(Point);            break;
         case DATA_TYPE_RECT:   DESTRUCT_DATA_TYPE(Rect);             break;
         case DATA_TYPE_STRING: DESTRUCT_DATA_TYPE(String);           break;
         case DATA_TYPE_REF:    DESTRUCT_DATA_TYPE(RefCountableRef);  break;
         default:               /* empty */                           break;
      }
      _dataType = newType;
      switch(_dataType)
      {
         case DATA_TYPE_POINT:  CONSTRUCT_DATA_TYPE(Point);           break;
         case DATA_TYPE_RECT:   CONSTRUCT_DATA_TYPE(Rect);            break;
         case DATA_TYPE_STRING: CONSTRUCT_DATA_TYPE(String);          break;
         case DATA_TYPE_REF:    CONSTRUCT_DATA_TYPE(RefCountableRef); break;
         default:               /* empty */                           break;
      }
   }
}

// All methods below this point are assumed to be called only when the MessageField has no AbstractDataArray object instantiated

uint32 MessageField :: SingleFlattenedSize() const
{
   MASSERT(_state == FIELD_STATE_INLINE, "SingleFlattenedSize() called on empty field");

   if (_typeCode == B_BOOL_TYPE) return sizeof(uint8); // bools are always flattened to one uint8 each
   else
   {
      const uint32 itemSizeBytes = SingleGetItemSize(0);

           if (_typeCode == B_MESSAGE_TYPE) return sizeof(uint32)+itemSizeBytes;  // special case: Message fields don't write number-of-items, for historical reasons
      else if (_typeCode == B_STRING_TYPE)  return sizeof(uint32)+sizeof(uint32)+GetInlineItemAsString().FlattenedSize();
      else
      {
         const uint32 fixedSize = Message::GetElementSize(_typeCode);
         if (fixedSize > 0) return fixedSize;  // for fixed-size elements with known size, no headers are necessary

         // if we got here, then it's the one uint32 for the object-count, one uint32 for the size-of-object, plus the space for the object itself
         const FlatCountable * fc = dynamic_cast<FlatCountable *>(GetInlineItemAsRefCountableRef()());
         return sizeof(uint32)+sizeof(uint32)+(fc?fc->FlattenedSize():0);
      }
   }
}

void MessageField :: SingleFlatten(DataFlattener flat) const
{
   MASSERT(_state == FIELD_STATE_INLINE, "SingleFlatten() called on empty field");

   switch(_typeCode)
   {
      case B_BOOL_TYPE:    flat.WriteByte(  GetInlineItemAsBool()?1:0); break;
      case B_DOUBLE_TYPE:  flat.WriteDouble(GetInlineItemAsDouble());   break;
      case B_FLOAT_TYPE:   flat.WriteFloat( GetInlineItemAsFloat());    break;
      case B_INT64_TYPE:   flat.WriteInt64( GetInlineItemAsInt64());    break;
      case B_INT32_TYPE:   flat.WriteInt32( GetInlineItemAsInt32());    break;
      case B_INT16_TYPE:   flat.WriteInt16( GetInlineItemAsInt16());    break;
      case B_INT8_TYPE:    flat.WriteInt8(  GetInlineItemAsInt8());     break;
      case B_TAG_TYPE:     /* do nothing */                             break;
      case B_POINTER_TYPE: /* do nothing */                             break;
      case B_POINT_TYPE:   flat.WriteFlat(GetInlineItemAsPoint());      break;
      case B_RECT_TYPE:    flat.WriteFlat(GetInlineItemAsRect());       break;

      case B_MESSAGE_TYPE:
      {
         const Message * msg = dynamic_cast<Message *>(GetInlineItemAsRefCountableRef()());
         if (msg) flat.WriteFlatWithLengthPrefix(*msg); // Note:  No number-of-items field is written, for entirely historical reasons :(
      }
      break;

      case B_STRING_TYPE:
         flat.WriteInt32(1);  // because we have one variable-sized object to write
         flat.WriteFlatWithLengthPrefix(GetInlineItemAsString());
      break;

      default:
      {
         // all other types will follow the variable-sized-objects-field convention
         flat.WriteInt32(1);  // because we have one variable-sized object to write

         const FlatCountable * fc = dynamic_cast<const FlatCountable *>(GetInlineItemAsRefCountableRef()());
         if (fc) flat.WriteFlatWithLengthPrefix(*fc);
            else flat.WriteInt32(0);  // no fc => length-prefix with value 0
      }
      break;
   }
}

// Note:  we assume here that we have enough bytes, at least for the fixed-size types, because we checked for that in MessageField::Unflatten()
status_t MessageField :: SingleUnflatten(DataUnflattener & unflat)
{
   switch(_typeCode)
   {
      case B_BOOL_TYPE:    SetInlineItemAsBool(  unflat.ReadByte()!=0);    break;
      case B_DOUBLE_TYPE:  SetInlineItemAsDouble(unflat.ReadDouble());     break;
      case B_FLOAT_TYPE:   SetInlineItemAsFloat( unflat.ReadFloat());      break;
      case B_INT64_TYPE:   SetInlineItemAsInt64( unflat.ReadInt64());      break;
      case B_INT32_TYPE:   SetInlineItemAsInt32( unflat.ReadInt32());      break;
      case B_INT16_TYPE:   SetInlineItemAsInt16( unflat.ReadInt16());      break;
      case B_INT8_TYPE:    SetInlineItemAsInt8(  unflat.ReadInt8());       break;
      case B_POINT_TYPE:   SetInlineItemAsPoint(unflat.ReadFlat<Point>()); break;
      case B_RECT_TYPE:    SetInlineItemAsRect (unflat.ReadFlat<Rect>());  break;
      case B_TAG_TYPE:     return B_UNIMPLEMENTED;  // tags should not be serialized!
      case B_POINTER_TYPE: return B_UNIMPLEMENTED;  // pointers should not be serialized!

      case B_MESSAGE_TYPE:
      {
         if (unflat.GetUnflattenRecursionCount() > MAX_MESSAGE_NESTING_DEPTH) return B_RESOURCE_LIMIT;

         // Note:  Message fields have no number-of-items field, for entirely historical reasons :(
         const uint32 msgSize = unflat.ReadInt32();
         if (msgSize != unflat.GetNumBytesAvailable()) return B_BAD_DATA;

         MessageRef msgRef = GetMessageFromPool();
         MRETURN_ON_ERROR(msgRef);

         {
            // (recurseLimiter) is here solely to artificially increase (unflat)'s recursion-counter by one
            // during the Unflatten() call, so that it limit-behavior will be consistent with the non-single-unflatten code path
            const DataUnflattenerRecursionCountIncrementer<DataUnflattener> recurseLimiter(unflat);
            MRETURN_ON_ERROR(msgRef()->Unflatten(unflat));
         }

         MRETURN_ON_ERROR(unflat.SeekToEnd());
         MRETURN_ON_ERROR(SetInlineItemAsRefCountableRef(msgRef.GetRefCountableRef()));
      }
      break;

      case B_STRING_TYPE:
      {
         // string type follows the variable-sized-objects-field convention
         if (unflat.ReadInt32() != 1) return B_BAD_DATA;  // wtf, if we're in this function there should only be one item!

         String s;
         MRETURN_ON_ERROR(unflat.ReadFlatWithLengthPrefix(s));
         SetInlineItemAsString(s);
      }
      break;

      default:
      {
         // all other types will follow the variable-sized-objects-field convention
         if (unflat.ReadInt32() != 1) return B_BAD_DATA;  // wtf, if we're in this function there should only be one item!

         const uint32 itemSize = unflat.ReadInt32();
         if (itemSize != unflat.GetNumBytesAvailable()) return B_BAD_DATA;  // our one item should take up the entire buffer, or something is wrong

         ByteBufferRef bbRef = GetByteBufferFromPool(unflat.GetNumBytesAvailable(), unflat.GetCurrentReadPointer());
         MRETURN_ON_ERROR(unflat.SeekToEnd());
         MRETURN_ON_ERROR(SetInlineItemAsRefCountableRef(bbRef.GetRefCountableRef()));
      }
      break;
   }

   _state = FIELD_STATE_INLINE;
   return unflat.GetStatus();
}

status_t MessageField :: SingleSetValue(const void * data, uint32 /*size*/)
{
   switch(_typeCode)
   {
      case B_BOOL_TYPE:    SetInlineItemAsBool(   data ? *static_cast<const bool          *>(data) : false);    break;
      case B_DOUBLE_TYPE:  SetInlineItemAsDouble( data ? *static_cast<const double        *>(data) : 0.0);      break;
      case B_FLOAT_TYPE:   SetInlineItemAsFloat(  data ? *static_cast<const float         *>(data) : 0.0f);     break;
      case B_INT64_TYPE:   SetInlineItemAsInt64(  data ? *static_cast<const int64         *>(data) : 0);        break;
      case B_INT32_TYPE:   SetInlineItemAsInt32(  data ? *static_cast<const int32         *>(data) : 0);        break;
      case B_INT16_TYPE:   SetInlineItemAsInt16(  data ? *static_cast<const int16         *>(data) : 0);        break;
      case B_INT8_TYPE:    SetInlineItemAsInt8(   data ? *static_cast<const int8          *>(data) : 0);        break;
      case B_POINTER_TYPE: SetInlineItemAsPointer(data ? *static_cast<const MFVoidPointer *>(data) : NULL);     break;
      case B_POINT_TYPE:   SetInlineItemAsPoint(  data ? *static_cast<const Point         *>(data) : Point());  break;
      case B_RECT_TYPE:    SetInlineItemAsRect(   data ? *static_cast<const Rect          *>(data) : Rect());   break;
      case B_STRING_TYPE:  SetInlineItemAsString( data ? *static_cast<const String        *>(data) : String()); break;
      case B_MESSAGE_TYPE: // fall through!
      default:  // we don't allow setting NULL Refs as values
         if (IsVoidPointerToNonNullRef<RefCountableRef>(data)) MRETURN_ON_ERROR(SetInlineItemAsRefCountableRef(*static_cast<const RefCountableRef *>(data)));
                                                          else return B_BAD_ARGUMENT;
   }

   _state = FIELD_STATE_INLINE;
   return B_NO_ERROR;
}

status_t MessageField :: SingleAddDataItem(const void * data, uint32 size)
{
   if (_state == FIELD_STATE_EMPTY)
   {
      MRETURN_ON_ERROR(SingleSetValue(data, size));

      _state = FIELD_STATE_INLINE;
   }
   else
   {
      // Oops, we need to allocate an array now!
      AbstractDataArrayRef adaRef = CreateDataArray(_typeCode);
      MRETURN_ON_ERROR(adaRef);
      MRETURN_ON_ERROR(adaRef()->AddDataItem(_union._data, size));  // add our existing single-item to the array
      MRETURN_ON_ERROR(adaRef()->AddDataItem(data,         size));  // then add the user's new item to the array also
      MRETURN_ON_ERROR(SetInlineItemAsRefCountableRef(adaRef.GetRefCountableRef()));

      _state = FIELD_STATE_ARRAY;
   }
   return B_NO_ERROR;
}

status_t MessageField :: SingleRemoveDataItem(uint32 index)
{
   if ((index > 0)||(_state != FIELD_STATE_INLINE)) return B_DATA_NOT_FOUND;

   SetInlineItemToNull();
   _state = FIELD_STATE_EMPTY;
   return B_NO_ERROR;
}

status_t MessageField :: SinglePrependDataItem(const void * data, uint32 size)
{
   if (_state == FIELD_STATE_EMPTY)
   {
      MRETURN_ON_ERROR(SingleSetValue(data, size));

      _state = FIELD_STATE_INLINE;
   }
   else
   {
      // Oops, we need to allocate an array now!
      AbstractDataArrayRef adaRef = CreateDataArray(_typeCode);
      MRETURN_ON_ERROR(adaRef);
      MRETURN_ON_ERROR(adaRef()->AddDataItem(_union._data, size));  // add our existing single-item to the array
      MRETURN_ON_ERROR(adaRef()->PrependDataItem(data,     size));
      MRETURN_ON_ERROR(SetInlineItemAsRefCountableRef(adaRef.GetRefCountableRef()));

      _state = FIELD_STATE_ARRAY;
   }
   return B_NO_ERROR;
}

status_t MessageField :: SingleFindDataItem(uint32 index, const void ** setDataLoc) const
{
   if ((_state != FIELD_STATE_INLINE)||(index > 0)) return B_DATA_NOT_FOUND;

   *setDataLoc = _union._data;
   return B_NO_ERROR;
}

status_t MessageField :: SingleReplaceDataItem(uint32 index, const void * data, uint32 size)
{
   if ((_state != FIELD_STATE_INLINE)||(index > 0)) return B_DATA_NOT_FOUND;
   return SingleSetValue(data, size);
}

// For a given absolutely-fixed-size-type, returns the number of bytes that this type will flatten to.
// For any other types, returns 0.
static uint32 GetFlattenedSizeForFixedSizeType(uint32 typeCode)
{
   switch(typeCode)
   {
      case B_BOOL_TYPE:    return 1;  // note:  NOT sizeof(bool)!
      case B_DOUBLE_TYPE:  return sizeof(double);
      case B_POINTER_TYPE: return sizeof(void *);   // pointer-fields are not flattened anyway, but for completeness
      case B_POINT_TYPE:   return 2*sizeof(float);
      case B_RECT_TYPE:    return 4*sizeof(float);
      case B_FLOAT_TYPE:   return sizeof(float);
      case B_INT64_TYPE:   return sizeof(int64);
      case B_INT32_TYPE:   return sizeof(int32);
      case B_INT16_TYPE:   return sizeof(int16);
      case B_INT8_TYPE:    return sizeof(int8);
      default:             return 0;
   }
}

uint32 MessageField :: SingleGetItemSize(uint32 index) const
{
   if ((_state == FIELD_STATE_EMPTY)||(index > 0)) return 0;  // no valid items to get the size of!

   switch(_typeCode)
   {
      case B_BOOL_TYPE:    return sizeof(bool);  // note: may be larger than 1, depending on the compiler!
      case B_DOUBLE_TYPE:  return sizeof(double);
      case B_POINTER_TYPE: return sizeof(void *);
      case B_POINT_TYPE:   return sizeof(Point);
      case B_RECT_TYPE:    return sizeof(Rect);
      case B_FLOAT_TYPE:   return sizeof(float);
      case B_INT64_TYPE:   return sizeof(int64);
      case B_INT32_TYPE:   return sizeof(int32);
      case B_INT16_TYPE:   return sizeof(int16);
      case B_INT8_TYPE:    return sizeof(int8);
      case B_STRING_TYPE:  return GetInlineItemAsString().FlattenedSize();

      default:
      {
         const FlatCountable * fc = dynamic_cast<FlatCountable *>(GetInlineItemAsRefCountableRef()());
         return fc ? fc->FlattenedSize() : 0;
      }
   }
}

uint32 MessageField :: SingleCalculateChecksum(bool countNonFlattenableFields) const
{
   MASSERT(_state == FIELD_STATE_INLINE, "SingleCalculateChecksum() called on empty field");

   uint32 ret = _typeCode + 1;  // +1 is for the one item we have
   switch(_typeCode)
   {
      case B_BOOL_TYPE:    ret += (uint32) (GetInlineItemAsBool() ? 1 : 0);      break;
      case B_DOUBLE_TYPE:  ret += CalculatePODChecksum(GetInlineItemAsDouble()); break;
      case B_FLOAT_TYPE:   ret += CalculatePODChecksum(GetInlineItemAsFloat());  break;
      case B_INT64_TYPE:   ret += CalculatePODChecksum(GetInlineItemAsInt64());  break;
      case B_INT32_TYPE:   ret += (uint32) GetInlineItemAsInt32();               break;
      case B_INT16_TYPE:   ret += (uint32) GetInlineItemAsInt16();               break;
      case B_INT8_TYPE:    ret += (uint32) GetInlineItemAsInt8();                break;

      case B_MESSAGE_TYPE:
      {
         const Message * m = static_cast<const Message *>(GetInlineItemAsRefCountableRef()());
         if (m) ret += m->CalculateChecksum(countNonFlattenableFields);
      }
      break;

      case B_POINTER_TYPE: /* do nothing */;                                     break;
      case B_POINT_TYPE:   ret += GetInlineItemAsPoint().CalculateChecksum();    break;
      case B_RECT_TYPE:    ret += GetInlineItemAsRect().CalculateChecksum();     break;
      case B_STRING_TYPE:  ret += GetInlineItemAsString().CalculateChecksum();   break;
      case B_TAG_TYPE:     /* do nothing */                                      break;

      default:
      {
         const FlatCountable * fc = dynamic_cast<const FlatCountable *>(GetInlineItemAsRefCountableRef()());
         if (fc)
         {
            const ByteBuffer * bb = dynamic_cast<const ByteBuffer *>(fc);
            if (bb) ret += bb->CalculateChecksum();
            else
            {
               ByteBuffer temp;
               if (fc->FlattenToByteBuffer(temp).IsOK()) ret += temp.CalculateChecksum();
            }
         }
      }
      break;
   }

   return ret;
}

bool MessageField :: SingleElementsAreFixedSize() const
{
   switch(_typeCode)
   {
      case B_BOOL_TYPE:
      case B_DOUBLE_TYPE:
      case B_POINTER_TYPE:
      case B_POINT_TYPE:
      case B_RECT_TYPE:
      case B_FLOAT_TYPE:
      case B_INT64_TYPE:
      case B_INT32_TYPE:
      case B_INT16_TYPE:
      case B_INT8_TYPE:
         return true;

      default:
         return false;
   }
}

bool MessageField :: SingleIsFlattenable() const
{
   return ((_typeCode != B_TAG_TYPE)&&(_typeCode != B_POINTER_TYPE));
}

static void PrintSingleItem(const OutputPrinter & p, const String & itemStr)
{
   PrintItemPreamble(p, 0);
   p.puts(itemStr());
   p.putc('\n');
}

template <typename T> void PrintFormattedSingleItem(const OutputPrinter & p, const char * fmt, T val)
{
   char buf[64]; muscleSprintf(buf, fmt, val);
   PrintSingleItem(p, buf);
}

void MessageField :: Print(const OutputPrinter & p, uint32 maxRecurseLevel) const
{
   if (HasArray()) GetArray()->Print(p, maxRecurseLevel);
              else SinglePrint(p, maxRecurseLevel);
}

void MessageField :: SinglePrint(const OutputPrinter & p, uint32 maxRecurseLevel) const
{
   if (_state == FIELD_STATE_INLINE)  // paranoia
   {
      switch(_typeCode)
      {
         case B_BOOL_TYPE:    PrintFormattedSingleItem(p, "[%i]", GetInlineItemAsBool());                     break;
         case B_DOUBLE_TYPE:  PrintFormattedSingleItem(p, "[%f]", GetInlineItemAsDouble());                   break;
         case B_FLOAT_TYPE:   PrintFormattedSingleItem(p, "[%f]", GetInlineItemAsFloat());                    break;
         case B_INT64_TYPE:   PrintFormattedSingleItem(p, "[" INT64_FORMAT_SPEC "]", GetInlineItemAsInt64()); break;
         case B_INT32_TYPE:   PrintFormattedSingleItem(p, "[" INT32_FORMAT_SPEC "]", GetInlineItemAsInt32()); break;
         case B_INT16_TYPE:   PrintFormattedSingleItem(p, "[%i]", GetInlineItemAsInt16());                    break;
         case B_INT8_TYPE:    PrintFormattedSingleItem(p, "[%i]", GetInlineItemAsInt8());                     break;

         case B_MESSAGE_TYPE:
            MessageDataArray::PrintItemDescription(p, 0, GetInlineItemAsRefCountableRef().DowncastTo<MessageRef>(), maxRecurseLevel);
         break;

         case B_POINTER_TYPE: PrintFormattedSingleItem(p, "[%p]", GetInlineItemAsPointer());                break;
         case B_POINT_TYPE:   PrintSingleItem(p, PointToString(GetInlineItemAsPoint()));                    break;
         case B_RECT_TYPE:    PrintSingleItem(p, RectToString(GetInlineItemAsRect()));                      break;
         case B_STRING_TYPE:  PrintSingleItem(p, GetInlineItemAsString().WithPrepend("[").WithAppend("]")); break;

         default:
         {
            const ByteBuffer * bb = dynamic_cast<const ByteBuffer *>(GetInlineItemAsRefCountableRef()());
            if (bb) ByteBufferDataArray::PrintItemDescription(p, 0, GetInlineItemAsRefCountableRef().DowncastTo<FlatCountableRef>());
               else PrintFormattedSingleItem(p, "%p", GetInlineItemAsRefCountableRef()());
         }
         break;
      }
   }
}

bool MessageField :: IsEqualTo(const MessageField & rhs, bool compareContents) const
{
   if (_typeCode != rhs._typeCode) return false;

   const uint32 mySize  = GetNumItems();
   const uint32 hisSize = rhs.GetNumItems();  // FogBugz #10980
   if (mySize != hisSize) return false;  // can't be equal if we don't have the same sizes
   if (mySize == 0)       return true;   // no more to compare, if we're both empty
   if (compareContents == false) return true;  // if we're not comparing contents, then that's all we need to check

   switch(_state)
   {
      case FIELD_STATE_INLINE:
         switch(rhs._state)
         {
            case FIELD_STATE_INLINE:
               // Case:  I'm inline, he's inline
               switch(_typeCode)
               {
                  case B_BOOL_TYPE:    return (GetInlineItemAsBool()   == rhs.GetInlineItemAsBool());
                  case B_DOUBLE_TYPE:  return (GetInlineItemAsDouble() == rhs.GetInlineItemAsDouble());
                  case B_FLOAT_TYPE:   return (GetInlineItemAsFloat()  == rhs.GetInlineItemAsFloat());
                  case B_INT64_TYPE:   return (GetInlineItemAsInt64()  == rhs.GetInlineItemAsInt64());
                  case B_INT32_TYPE:   return (GetInlineItemAsInt32()  == rhs.GetInlineItemAsInt32());
                  case B_INT16_TYPE:   return (GetInlineItemAsInt16()  == rhs.GetInlineItemAsInt16());
                  case B_INT8_TYPE:    return (GetInlineItemAsInt8()   == rhs.GetInlineItemAsInt8());

                  case B_MESSAGE_TYPE:
                  {
                     const Message * myMsg  = dynamic_cast<Message *>(GetInlineItemAsRefCountableRef()());
                     const Message * hisMsg = dynamic_cast<Message *>(rhs.GetInlineItemAsRefCountableRef()());
                     return AreMessagePointersDeeplyEqual(myMsg, hisMsg);
                  }

                  case B_POINTER_TYPE: return (GetInlineItemAsPointer() == rhs.GetInlineItemAsPointer());
                  case B_POINT_TYPE:   return (GetInlineItemAsPoint()   == rhs.GetInlineItemAsPoint());
                  case B_RECT_TYPE:    return (GetInlineItemAsRect()    == rhs.GetInlineItemAsRect());
                  case B_STRING_TYPE:  return (GetInlineItemAsString()  == rhs.GetInlineItemAsString());
                  case B_TAG_TYPE:     return (GetInlineItemAsRefCountableRef()() == rhs.GetInlineItemAsRefCountableRef()());
                  default:             return CompareRefCountables(GetInlineItemAsRefCountableRef()(), rhs.GetInlineItemAsRefCountableRef()());
               }
            break;

            case FIELD_STATE_ARRAY:
            {
               // Case:  I'm inline, he's array
               const void * hisData;
               if (rhs.GetArray()->FindDataItem(0, &hisData).IsError()) return false;  // semi-paranoia: this call should never fail

               switch(_typeCode)
               {
                  case B_BOOL_TYPE:    return (GetInlineItemAsBool()   == *(static_cast<const bool   *>(hisData)));
                  case B_DOUBLE_TYPE:  return (GetInlineItemAsDouble() == *(static_cast<const double *>(hisData)));
                  case B_FLOAT_TYPE:   return (GetInlineItemAsFloat()  == *(static_cast<const float  *>(hisData)));
                  case B_INT64_TYPE:   return (GetInlineItemAsInt64()  == *(static_cast<const int64  *>(hisData)));
                  case B_INT32_TYPE:   return (GetInlineItemAsInt32()  == *(static_cast<const int32  *>(hisData)));
                  case B_INT16_TYPE:   return (GetInlineItemAsInt16()  == *(static_cast<const int16  *>(hisData)));
                  case B_INT8_TYPE:    return (GetInlineItemAsInt8()   == *(static_cast<const int8   *>(hisData)));

                  case B_MESSAGE_TYPE:
                  {
                     const Message * myMsg  = dynamic_cast<Message *>(GetInlineItemAsRefCountableRef()());
                     const Message * hisMsg = dynamic_cast<Message *>((*(static_cast<const RefCountableRef *>(hisData)))());
                     return AreMessagePointersDeeplyEqual(myMsg, hisMsg);
                  }
                  // no break necessary since we never get here

                  case B_POINTER_TYPE: return (GetInlineItemAsPointer() == *(static_cast<const MFVoidPointer *>(hisData)));
                  case B_POINT_TYPE:   return (GetInlineItemAsPoint()   == *(static_cast<const Point  *>(hisData)));
                  case B_RECT_TYPE:    return (GetInlineItemAsRect()    == *(static_cast<const Rect   *>(hisData)));
                  case B_STRING_TYPE:  return (GetInlineItemAsString()  == *(static_cast<const String *>(hisData)));
                  case B_TAG_TYPE:     return (GetInlineItemAsRefCountableRef()() == (*(static_cast<const RefCountableRef *>(hisData)))());
                  default:             return CompareRefCountables(GetInlineItemAsRefCountableRef()(), (*(static_cast<const RefCountableRef *>(hisData)))());
               }
            }
            break;

            default:
               MCRASH("MessageField::IsEqualTo():  Bad _state B!");
            break;
         }
      break;

      case FIELD_STATE_ARRAY:
              if (rhs.HasArray())                   return GetArray()->IsEqualTo(rhs.GetArray(), compareContents);
         else if (rhs._state == FIELD_STATE_INLINE) return rhs.IsEqualTo(*this, compareContents);  // no sense duplicating code
         // fall through
      default:
         MCRASH("MessageField::IsEqualTo():  Bad _state C!");
      break;
   }

   return false;  // we should never get here anyway, but having this avoids a compiler warning
}

MessageField & MessageField :: operator = (const MessageField & rhs)
{
   // First, get rid of any existing state we are holding
   SetInlineItemToNull();
   _state = FIELD_STATE_EMPTY;

   _typeCode = rhs._typeCode;
   switch(rhs._state)
   {
      case FIELD_STATE_EMPTY:
        // do nothing
      break;

      case FIELD_STATE_INLINE:
      {
         const status_t ret = SingleSetValue(rhs._union._data, Message::GetElementSize(_typeCode));
         if (ret.IsError())
         {
            LogTime(MUSCLE_LOG_ERROR, "MessageField::operator=():  SingleSetValue() failed [%s]\n", ret());
            MCRASH("SingleSetValue() failed");
         }
      }
      break;

      case FIELD_STATE_ARRAY:
      {
         status_t ret;
         if (SetInlineItemAsRefCountableRef(rhs.GetInlineItemAsRefCountableRef()).IsOK(ret)) _state = FIELD_STATE_ARRAY; // note that the array is owned by two MessageFields at this point!
         else
         {
            LogTime(MUSCLE_LOG_ERROR, "MessageField::operator=():  SetInlineItemAsRefCountableRef() failed [%s]\n", ret());
            MCRASH("SingleSetValue() failed");
         }
      }
      break;

      default:
         MCRASH("MessageField: Unknown field state!");
      break;
   }
   return *this;
}

AbstractDataArrayRef MessageField :: CreateDataArray(uint32 typeCode) const
{
   AbstractDataArrayRef ada;
   switch(typeCode)
   {
      case B_BOOL_TYPE:    ada.SetRef(NEWFIELD(BoolDataArray));    break;
      case B_DOUBLE_TYPE:  ada.SetRef(NEWFIELD(DoubleDataArray));  break;
      case B_POINTER_TYPE: ada.SetRef(NEWFIELD(PointerDataArray)); break;
      case B_POINT_TYPE:   ada.SetRef(NEWFIELD(PointDataArray));   break;
      case B_RECT_TYPE:    ada.SetRef(NEWFIELD(RectDataArray));    break;
      case B_FLOAT_TYPE:   ada.SetRef(NEWFIELD(FloatDataArray));   break;
      case B_INT64_TYPE:   ada.SetRef(NEWFIELD(Int64DataArray));   break;
      case B_INT32_TYPE:   ada.SetRef(NEWFIELD(Int32DataArray));   break;
      case B_INT16_TYPE:   ada.SetRef(NEWFIELD(Int16DataArray));   break;
      case B_INT8_TYPE:    ada.SetRef(NEWFIELD(Int8DataArray));    break;
      case B_MESSAGE_TYPE: ada.SetRef(NEWFIELD(MessageDataArray)); break;
      case B_STRING_TYPE:  ada.SetRef(NEWFIELD(StringDataArray));  break;
      case B_TAG_TYPE:     ada.SetRef(NEWFIELD(TagDataArray));     break;
      default:
         ada.SetRef(NEWFIELD(ByteBufferDataArray));
         (static_cast<ByteBufferDataArray*>(ada()))->SetTypeCode(typeCode);
         break;
   }
   return ada;
}

status_t MessageField :: EnsurePrivate()
{
   switch(_state)
   {
      case FIELD_STATE_ARRAY:
         if (GetInlineItemAsRefCountableRef().IsRefPrivate() == false)
         {
            AbstractDataArrayRef clone = GetArray()->Clone();
            MRETURN_ON_ERROR(clone);
            MRETURN_ON_ERROR(SetInlineItemAsRefCountableRef(clone));
         }
      break;

      case FIELD_STATE_INLINE:
         if ((_dataType == DATA_TYPE_REF)&&(_typeCode != B_TAG_TYPE))  // deliberately not duplicating tag-types
         {
            RefCountableRef & rcRef = GetInlineItemAsRefCountableRef();
            if (rcRef())
            {
               const status_t ret = rcRef.EnsureRefIsPrivate();
               if (ret.IsError())
               {
                  const FlatCountable * fc = dynamic_cast<FlatCountable *>(rcRef());
                  return fc ? SetInlineItemAsRefCountableRef(fc->FlattenToByteBuffer().GetRefCountableRef()) : ret;
               }
               return ret;
            }
         }
      break;

      default:
         // do nothing
      break;
   }

   return B_NO_ERROR;
}

status_t MessageField :: ReplaceFlatCountableDataItem(uint32 index, muscle::Ref<muscle::FlatCountable> const & fcRef)
{
   switch(_state)
   {
      case FIELD_STATE_INLINE:
         return SetInlineItemAsRefCountableRef(fcRef.GetRefCountableRef());

      case FIELD_STATE_ARRAY:
      {
         // Note that I don't check for MessageDataArray here since it's already been handled in the calling method
         ByteBufferDataArray * bbda = dynamic_cast<ByteBufferDataArray *>(GetArray());
         if (bbda)
         {
            ByteBufferRef bbRef = fcRef.DowncastTo<ByteBufferRef>();
            return bbRef() ? bbda->ReplaceDataItem(index, &bbRef, sizeof(bbRef)) : B_TYPE_MISMATCH;
         }

         TagDataArray * tda = dynamic_cast<TagDataArray *>(GetArray());
         if (tda)
         {
            RefCountableRef rcRef = fcRef.GetRefCountableRef();
            return tda->ReplaceDataItem(index, &rcRef, sizeof(rcRef));
         }

         return B_BAD_OBJECT;
      }
      break;

      case FIELD_STATE_EMPTY: return B_DATA_NOT_FOUND;
      default:                return B_LOGIC_ERROR;
   }
}

uint32 MessageField :: GetNumItemsInFlattenedBuffer(const uint8 * bytes, uint32 numBytes) const
{
   const uint32 fsItemSize = GetFlattenedSizeForFixedSizeType(_typeCode);

        if (fsItemSize > 0) return numBytes/fsItemSize;
   else if (_typeCode == B_MESSAGE_TYPE)
   {
      // special case for the Message type since it doesn't have a number-of-items-count, annoyingly enough
      if (numBytes < sizeof(uint32)) return 0;  // huh?

      const uint32 firstMsgSize = DefaultEndianConverter::Import<uint32>(bytes);
      numBytes -= sizeof(uint32);                 // this must be done exactly here!
      if (firstMsgSize > numBytes) return 0;      // malformed buffer size?
      return (firstMsgSize == numBytes) ? 1 : 2;  // we don't need to count the actual number of Messages for now
   }
   else
   {
      // For all other types, the first four bytes in the buffer is the number-of-items-count
      if (numBytes < sizeof(uint32)) return 0;  // huh?
      return DefaultEndianConverter::Import<uint32>(bytes);
   }
}

status_t MessageField :: Unflatten(DataUnflattener & unflat)
{
   _state = FIELD_STATE_EMPTY;  // semi-paranoia
   SetInlineItemToNull();       // ditto

   const uint32 numItemsInBuffer = GetNumItemsInFlattenedBuffer(unflat.GetCurrentReadPointer(), unflat.GetNumBytesAvailable());
   if (numItemsInBuffer == 1) return SingleUnflatten(unflat);
   else
   {
      AbstractDataArrayRef adaRef = CreateDataArray(_typeCode);
      if (adaRef() == NULL) return B_OUT_OF_MEMORY;

      MRETURN_ON_ERROR(unflat.ReadFlat(*adaRef()));
      MRETURN_ON_ERROR(SetInlineItemAsRefCountableRef(adaRef.GetRefCountableRef()));
      _state = FIELD_STATE_ARRAY;
      return B_NO_ERROR;
   }
}

const Rect & MessageField :: GetItemAtAsRect(uint32 index) const
{
   switch(_state)
   {
      case FIELD_STATE_ARRAY:
      {
         const RectDataArray * rda = dynamic_cast<const RectDataArray *>(GetArray());
         if (rda) return rda->ItemAt(index);
      }
      break;

      case FIELD_STATE_INLINE: return GetInlineItemAsRect();
      default:                 /* do nothing */ break;
   }
   return GetDefaultObjectForType<Rect>();
}

const Point & MessageField :: GetItemAtAsPoint(uint32 index) const
{
   switch(_state)
   {
      case FIELD_STATE_ARRAY:
      {
         const PointDataArray * pda = dynamic_cast<const PointDataArray *>(GetArray());
         if (pda) return pda->ItemAt(index);
      }
      break;

      case FIELD_STATE_INLINE: return GetInlineItemAsPoint();
      default:                 /* do nothing */ break;
   }
   return GetDefaultObjectForType<Point>();
}

const String & MessageField :: GetItemAtAsString(uint32 index) const
{
   switch(_state)
   {
      case FIELD_STATE_ARRAY:
      {
         const StringDataArray * sda = dynamic_cast<const StringDataArray *>(GetArray());
         if (sda) return sda->ItemAt(index);
      }
      break;

      case FIELD_STATE_INLINE: return GetInlineItemAsString();
      default:                 /* do nothing */ break;
   }
   return GetDefaultObjectForType<String>();
}

RefCountableRef MessageField :: GetItemAtAsRefCountableRef(uint32 index) const
{
   switch(_state)
   {
      case FIELD_STATE_ARRAY:  return GetArray()->GetItemAtAsRefCountableRef(index);
      case FIELD_STATE_INLINE: return GetInlineItemAsRefCountableRef();
      default:                 /* do nothing */ break;
   }
   return GetDefaultObjectForType<RefCountableRef>();
}

void MessageField :: Clear()
{
   SetInlineItemToNull();
   _state = FIELD_STATE_EMPTY;
}

uint32 MessageField :: TemplatedFlattenedSize(const MessageField * optPayloadField) const
{
   const uint32 numItemsInTemplateField = GetNumItems();
   const uint32 numItemsInPayloadField  = optPayloadField ? optPayloadField->GetNumItems() : 0;

   if (_typeCode == B_MESSAGE_TYPE)
   {
      uint32 numBytes = (1+numItemsInTemplateField)*sizeof(uint32);  // 1 for number-of-Messages header, plus one Message-size-sub-header per sub-Message
      for (uint32 i=0; i<numItemsInTemplateField; i++)
      {
         const Message * templateSubMsg   = static_cast<const Message *>(GetItemAtAsRefCountableRef(i)());
         const Message * optPayloadSubMsg = (i<numItemsInPayloadField)?static_cast<const Message *>(optPayloadField->GetItemAtAsRefCountableRef(i)()):NULL;
         const Message * srcMsg           = optPayloadSubMsg?optPayloadSubMsg:templateSubMsg;
         numBytes += srcMsg->TemplatedFlattenedSize(*templateSubMsg);
      }
      return numBytes;
   }
   else if (optPayloadField)
   {
      if (ElementsAreFixedSize()) return FlattenedSize();  // since in the fixed-elements-size case, what the elements' values are doesn't affect the size

      // In this case we have to mix-and-match, and I'm just going to have to write out the necessary
      // logic here, since it's not possible to implement it efficiently using only calls to FlattenedSize()
      uint32 numBytes = (1+numItemsInTemplateField) * sizeof(uint32);  // 1 uint32 for the number-of-items header, plus 1 item-size header per variable-sized item
      for (uint32 i=0; i<numItemsInTemplateField; i++) numBytes += ((i<numItemsInPayloadField)?optPayloadField:this)->GetItemSize(i);
      return numBytes;
   }
   else return FlattenedSize();  // no payload field means we'll be flattening entirely from the template-Message's field-data
}

void MessageField :: TemplatedFlatten(const MessageField * optPayloadField, uint8 * & buf) const
{
   const uint32 numItemsInPayloadField  = optPayloadField ? optPayloadField->GetNumItems() : 0;
   const uint32 numItemsInTemplateField = GetNumItems();

   if (_typeCode == B_MESSAGE_TYPE)
   {
      DefaultEndianConverter::Export(numItemsInTemplateField, buf); buf += sizeof(uint32);
      for (uint32 i=0; i<numItemsInTemplateField; i++)
      {
         const ConstRefCountableRef tmpSMRef = GetItemAtAsRefCountableRef(i);  // kept separate here to make clang-tidy happy
         const Message * templateSubMsg      = static_cast<const Message *>(tmpSMRef());
         const ConstRefCountableRef tmpPYRef = (i<numItemsInPayloadField) ? optPayloadField->GetItemAtAsRefCountableRef(i) : ConstRefCountableRef();
         const Message * optPayloadSubMsg    = static_cast<const Message *>(tmpPYRef());
         const Message * srcMsg              = optPayloadSubMsg ? optPayloadSubMsg : templateSubMsg;
         const uint32 subMsgSize             = srcMsg->TemplatedFlattenedSize(*templateSubMsg);
         DefaultEndianConverter::Export(subMsgSize, buf); buf += sizeof(uint32);

         srcMsg->TemplatedFlatten(*templateSubMsg, DataFlattener(buf, subMsgSize));
         buf += subMsgSize;
      }
   }
   else
   {
      if ((optPayloadField)&&(numItemsInTemplateField > 0))
      {
         if (numItemsInPayloadField >= numItemsInTemplateField)
         {
            optPayloadField->TemplatedFlatten(DataFlattener(buf, optPayloadField->TemplatedFlattenedSize(numItemsInTemplateField)), numItemsInTemplateField);
         }
         else
         {
            // In this case the payload-field has fewer values than the template-field, and therefore
            // I want the result to contain the payload-field-values when possible, with template-field's
            // values used to pad out the flattened-data to the expected size.
            //
            // I don't really like this implementation since it requires allocating memory and therefore
            // could conceivably fail, but I don't have a better idea right now (short of reimplementing
            // all of the Flatten() methods to handle this case, which would complicate their implementation considerably)
            status_t ret;
            MessageField synthField = *this;
            if (synthField.EnsurePrivate().IsOK(ret))
            {
               const uint32 itemSize = synthField.ElementsAreFixedSize() ? optPayloadField->GetItemSize(0) : ((uint32) ((_typeCode == B_STRING_TYPE) ? sizeof(String) : sizeof(RefCountableRef)));
               for (uint32 i=0; i<numItemsInPayloadField; i++)
               {
                  const void * ptr = NULL;
                  if (optPayloadField->FindDataItem(i, &ptr).IsOK(ret))
                  {
                     if (synthField.ReplaceDataItem(i, ptr, itemSize).IsError(ret))
                     {
                        LogTime(MUSCLE_LOG_ERROR, "TemplatedFlatten:  ReplaceDataItem(" UINT32_FORMAT_SPEC ") failed! [%s]\n", i, ret());
                        break;
                     }
                  }
                  else
                  {
                     LogTime(MUSCLE_LOG_ERROR, "TemplatedFlatten:  FindDataItem(" UINT32_FORMAT_SPEC ") failed! [%s]\n", i, ret());
                     break;
                  }
               }
            }
            else LogTime(MUSCLE_LOG_ERROR, "TemplatedFlatten:  EnsurePrivate() failed! [%s]\n", ret());

            const MessageField * mf = ret.IsOK() ? &synthField : this;
            mf->TemplatedFlatten(DataFlattener(buf, mf->FlattenedSize()), MUSCLE_NO_LIMIT);
         }
      }
      else TemplatedFlatten(DataFlattener(buf, FlattenedSize()), MUSCLE_NO_LIMIT);  // no payload field means we'll be flattening entirely from the template-Message's field-data

      buf += TemplatedFlattenedSize(optPayloadField);  // advance the pointer for the next call
   }
}

status_t MessageField :: TemplatedUnflatten(Message & unflattenTo, const String & fieldName, DataUnflattener & unflat) const
{
   MessageField * mf;
   MRETURN_ON_ERROR(unflattenTo.GetOrCreateMessageField(fieldName, _typeCode, mf));

   if (mf->ElementsAreFixedSize())
   {
      const uint32 mfSize = FlattenedSize();
      if (unflat.GetNumBytesAvailable() < mfSize)
      {
         LogTime(MUSCLE_LOG_DEBUG, "MessageField::TemplatedUnflatten():  Not enough bytes for field [%s] (" UINT32_FORMAT_SPEC "/" UINT32_FORMAT_SPEC ")\n", fieldName(), unflat.GetNumBytesAvailable(), mfSize);
         return B_BAD_DATA;
      }
      return unflat.ReadFlat(*mf, mfSize);
   }
   else
   {
      DataUnflattener calcSizeUnflat(unflat.GetCurrentReadPointer(), unflat.GetNumBytesAvailable());

      const uint32 numItems = calcSizeUnflat.ReadInt32();
      MRETURN_ON_ERROR(calcSizeUnflat.GetStatus());

      const uint32 expectedNumItems = GetNumItems();
      if (numItems != expectedNumItems)
      {
         LogTime(MUSCLE_LOG_DEBUG, "MessageField::TemplatedUnflatten():  number-of-items-field [%s] has wrong value (" UINT32_FORMAT_SPEC "/" UINT32_FORMAT_SPEC ")\n", fieldName(), numItems, expectedNumItems);
         return B_BAD_DATA;
      }

      const bool doCustomMessageUnflatten = (_typeCode == B_MESSAGE_TYPE);
      if (doCustomMessageUnflatten) MRETURN_ON_ERROR(unflat.SeekRelative(sizeof(uint32)));  // account for numItems field read

      // Use (calcSizeUnflat) to calculate the bytes-size to pass to mf->Unflatten(), by walking the items-list
      for (uint32 i=0; i<expectedNumItems; i++)
      {
         const uint32 itemSize = calcSizeUnflat.ReadInt32();
         MRETURN_ON_ERROR(calcSizeUnflat.GetStatus());

         if (doCustomMessageUnflatten)
         {
            MRETURN_ON_ERROR(unflat.SeekRelative(sizeof(uint32)));  // account for itemSize field read

            // Gotta use custom-unflattening-logic here, since the regular MessageField::Unflatten() expects
            // to see the traditional full-metadata-included data-format, but our sub-Message's data is
            // expected to be in the new templated/raw-data-only minimal format instead.
            MessageRef subMsg = GetMessageFromPool();
            MRETURN_ON_ERROR(subMsg);

            DataUnflattener tempUnflat(calcSizeUnflat.GetCurrentReadPointer(), muscleMin(itemSize, calcSizeUnflat.GetNumBytesAvailable()));
            MRETURN_ON_ERROR(subMsg()->TemplatedUnflatten(*static_cast<const Message *>(GetItemAtAsRefCountableRef(i)()), tempUnflat));
            MRETURN_ON_ERROR(calcSizeUnflat.SeekRelative(itemSize));
            MRETURN_ON_ERROR(unflat.SeekRelative(itemSize));
            MRETURN_ON_ERROR(mf->AddDataItem(&subMsg, sizeof(subMsg)));
         }
         else MRETURN_ON_ERROR(calcSizeUnflat.SeekRelative(itemSize));
      }

      return doCustomMessageUnflatten ? B_NO_ERROR : unflat.ReadFlat(*mf, calcSizeUnflat.GetNumBytesRead());
   }
}

} // end namespace muscle
