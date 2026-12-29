/* This file is Copyright 2000-2026 Meyer Sound Laboratories Inc.  See the included LICENSE.txt file for details. */

#ifndef MuscleTuple_h
#define MuscleTuple_h

#include <math.h>  // here for subclasses to use
#include "support/MuscleSupport.h"

namespace muscle {

// this macro is the implementation for operator+=(const ItemType & value) and friends
// I made the macro just to avoid having to copy-and-paste the same code in four different places
#define MUSCLE_TUPLE_ADJUST_BY_ITEM_IMP(op, value)       \
   if (IsItemLocatedInThisContainer(value))              \
   {                                                     \
      const ItemType temp(value);                        \
      return operator op(temp);                          \
   }                                                     \
   else                                                  \
   {                                                     \
      for (int i=0; i<NumItems; i++) _items[i] op value; \
      return *this;                                      \
   }

/** Templated base class representing a fixed-size array of numeric values that can be operated on in parallel.
  * @tparam NumItems the number of items to hold in the Tuple
  * @tparam ItemType the type of each of the items
  */
template <int NumItems, class ItemType> class MUSCLE_NODISCARD Tuple
{
public:
   /** Default ctor;  All values are set to their default value. */
   MUSCLE_CONSTEXPR_17 Tuple() {Reset();}

   /** Value constructor.  All items are set to (value)
     * @param value an item-value to set all of our item-value-slots to
     */
   MUSCLE_CONSTEXPR_17 Tuple(const ItemType & value) {*this = value;}

   /** @copydoc DoxyTemplate::DoxyTemplate(const DoxyTemplate &) */
   MUSCLE_CONSTEXPR_17 Tuple(const Tuple & rhs) {*this = rhs;}

#ifndef MUSCLE_AVOID_CPLUSPLUS11
   /** @copydoc DoxyTemplate::DoxyTemplate(DoxyTemplate &&) */
   MUSCLE_CONSTEXPR_17 Tuple(Tuple && rhs) {*this = std_move_if_available(rhs);}
#endif

   /** Silly constructor -- This constructor does no initialization at all.  The arguments are here merely to differentiate it
    *  from the other constructors, and are ignored.  When this constructor is used, the items in this Tuple will be in an
    *  undefined state and their state should be set to something definite before use.  (Exception:  if the items are
    *  class objects with constructors, those constructors will still be called)
    */
   MUSCLE_CONSTEXPR Tuple(bool, bool) {/* empty */}

   /** @copydoc DoxyTemplate::operator=(const DoxyTemplate &) */
   Tuple & operator =(const Tuple & rhs) {if (this != &rhs) {for (int i=0; i<NumItems; i++) _items[i] = rhs._items[i];} return *this;}

#ifndef MUSCLE_AVOID_CPLUSPLUS11
   /** @copydoc DoxyTemplate::operator=(DoxyTemplate &&) */
   Tuple & operator =(Tuple && rhs) {if (this != &rhs) {for (int i=0; i<NumItems; i++) _items[i] = std_move_if_available(rhs._items[i]);} return *this;}
#endif

   /** Assignment operator for copying data in from an appropriately-sized array.
     * @param values an array of (NumItems) values tha we should set our own values to equal
     */
   Tuple & operator =(const ItemType values[NumItems]) {for (int i=0; i<NumItems; i++) (*this)[i] = values[i]; return *this;}

   /** Assignment operator for setting all values to the same value.
     * @param value a value that we should set all of our own values to equal
     */
   Tuple & operator =(const ItemType & value) {for (int i=0; i<NumItems; i++) (*this)[i] = value; return *this;}

   /** Adds all indices in (rhs) to their counterparts in this object.
     * @param rhs the Tuple whose values we should add to our own corresponding values
     */
   Tuple & operator +=(const Tuple & rhs) {for (int i=0; i<NumItems; i++) _items[i] += rhs._items[i]; return *this;}

   /** Subtracts all indices in (rhs) from their counterparts in this object.
     * @param rhs the Tuple whose values we should subtract from our own corresponding values
     */
   Tuple & operator -=(const Tuple & rhs) {for (int i=0; i<NumItems; i++) _items[i] -= rhs._items[i]; return *this;}

   /** Multiplies all indices in this object by their counterparts in this (rhs).
     * @param rhs the Tuple whose values we should multiply our own corresponding values by
     */
   Tuple & operator *=(const Tuple & rhs) {for (int i=0; i<NumItems; i++) _items[i] *= rhs._items[i]; return *this;}

   /** Divides all indices in this object by their counterparts in this object (rhs).
     * @param rhs the Tuple whose values we should divide our own corresponding values by
     */
   Tuple & operator /=(const Tuple & rhs) {for (int i=0; i<NumItems; i++) _items[i] /= rhs._items[i]; return *this;}

   /** Adds (value) to all indices in this object
     * @param value the value to add to each of our own values
     */
   Tuple & operator +=(const ItemType & value) {MUSCLE_TUPLE_ADJUST_BY_ITEM_IMP(+=, value);}

   /** Subtracts (value) from all indices in this object.
     * @param value the value to subtract from each of our own values
     */
   Tuple & operator -=(const ItemType & value) {MUSCLE_TUPLE_ADJUST_BY_ITEM_IMP(-=, value);}

   /** Multiplies all indices in this object by (value)
     * @param value the value to multiple each of our own values by
     */
   Tuple & operator *=(const ItemType & value) {MUSCLE_TUPLE_ADJUST_BY_ITEM_IMP(*=, value);}

   /** Divides all indices in this object by (value)
     * @param value the value to divide each of our own values by
     */
   Tuple & operator /=(const ItemType & value) {MUSCLE_TUPLE_ADJUST_BY_ITEM_IMP(/=, value);}

   /** Shifts the values of the indices left (numPlaces) spaces.  Default values (typically zero) are filled in on the right.
     * @param numPlaces How many places to shift our values left by
     */
   Tuple & operator <<=(int numPlaces) {ShiftValuesLeft(numPlaces); return *this;}

   /** Shifts the values of the indices right (numPlaces) spaces.  Default values (typically zero) are filled in on the left.
     * @param numPlaces How many places to shift our values right by
     */
   Tuple & operator >>=(int numPlaces) {ShiftValuesRight(numPlaces); return *this;}

   /** @copydoc DoxyTemplate::operator==(const DoxyTemplate &) const */
   bool operator ==(const Tuple & rhs) const {if (this != &rhs) {for (int i=0; i<NumItems; i++) if (_items[i] != rhs._items[i]) return false;} return true;}

   /** @copydoc DoxyTemplate::operator!=(const DoxyTemplate &) const */
   bool operator !=(const Tuple & rhs) const {return !(*this == rhs);}

   /** @copydoc DoxyTemplate::operator<(const DoxyTemplate &) const */
   bool operator < (const Tuple &rhs) const {if (this != &rhs) {for (int i=0; i<NumItems; i++) {if (_items[i] < rhs._items[i]) return true; if (_items[i] > rhs._items[i]) return false;}} return false;}

   /** @copydoc DoxyTemplate::operator>(const DoxyTemplate &) const */
   bool operator > (const Tuple &rhs) const {if (this != &rhs) {for (int i=0; i<NumItems; i++) {if (_items[i] > rhs._items[i]) return true; if (_items[i] < rhs._items[i]) return false;}} return false;}

   /** @copydoc DoxyTemplate::operator<=(const DoxyTemplate &) const */
   bool operator <=(const Tuple &rhs) const {return !(*this > rhs);}

   /** @copydoc DoxyTemplate::operator>=(const DoxyTemplate &) const */
   bool operator >=(const Tuple &rhs) const {return !(*this < rhs);}

   /** Read-write array operator (not bounds-checked)
     * @param i the index of the value to return.  Should be in the range [0, NumItems).
     */
   MUSCLE_NODISCARD MUSCLE_CONSTEXPR_17 ItemType & operator [](uint32 i) {return _items[i];}

   /** Read-only array operator (not bounds-checked)
     * @param i the index of the value to return.  Should be in the range [0, NumItems).
     */
   MUSCLE_NODISCARD MUSCLE_CONSTEXPR_17 const ItemType & operator [](uint32 i) const {return _items[i];}

   /** Returns the dot-product of (this) and (rhs)
     * @param rhs the other Tuple to calculate the dot-product of
     */
   MUSCLE_NODISCARD ItemType DotProduct(const Tuple & rhs) const {ItemType dp = ItemType(); for (int i=0; i<NumItems; i++) dp += (_items[i]*rhs._items[i]); return dp;}

   /** Returns true iff one of our member items is equal to (value).
     * @param value the item-value to check to see if we contain
     */
   MUSCLE_NODISCARD bool Contains(const ItemType & value) const {return (IndexOf(value) >= 0);}

   /** Returns the index of the first value equal to (value), or -1 if not found.
     * @param value the item-value to look for the first instance of
     */
   MUSCLE_NODISCARD int IndexOf(const ItemType & value) const {for (int i=0; i<NumItems; i++) if (_items[i] == value) return i; return -1;}

   /** Returns the index of the last value equal to (value), or -1 if not found.
     * @param value the item-value to look for the final instance of
     */
   MUSCLE_NODISCARD int LastIndexOf(const ItemType & value) const {for (int i=NumItems-1; i>=0; i--) if (_items[i] == value) return i; return -1;}

   /** Works like strcmp(), only for a tuple.
     * @param rhs the Tuple to compare against
     */
   MUSCLE_NODISCARD int Compare(const Tuple & rhs) const {for (int i=0; i<NumItems; i++) {if (_items[i] < rhs[i]) return -1; if (_items[i] > rhs[i]) return 1;} return 0;}

   /** Returns the maximum value from amongst all the items in the tuple */
   MUSCLE_NODISCARD ItemType GetMaximumValue() const {ItemType maxv = _items[0]; for (int i=1; i<NumItems; i++) if (_items[i] > maxv) maxv = _items[i]; return maxv;}

   /** Returns the minimum value from amongst all the items in the tuple */
   MUSCLE_NODISCARD ItemType GetMinimumValue() const {ItemType minv = _items[0]; for (int i=1; i<NumItems; i++) if (_items[i] < minv) minv = _items[i]; return minv;}

   /** Multiplies each value by itself, and returns the sum */
   MUSCLE_NODISCARD ItemType GetLengthSquared() const {ItemType sum = ItemType(); for (int i=0; i<NumItems; i++) sum += (_items[i]*_items[i]); return sum;}

   /** Returns the number of times (value) appears in this tuple
     * @param value the item-value to count the appearances of
     */
   MUSCLE_NODISCARD uint32 GetNumInstancesOf(const ItemType & value) const {uint32 count = 0; for (int i=0; i<NumItems; i++) if (_items[i] == value) count++; return count;}

   /** Returns true iff the all index values in the given range match those of the given Tuple
     * @param matchAgainst The Tuple to do a partial index value match against
     * @param startIndex The first index to match on.  Defaults to zero.
     * @param endIndex The last index to match on, plus one.  Values that are greater than the number of items in the tuple will
     *                 be capped to (the number of items in the tuple).  Defaults to MUSCLE_NO_LIMIT.
     * @return true iff all indices in the range are equal, else false.
     */
   MUSCLE_NODISCARD bool MatchSubrange(const Tuple & matchAgainst, uint32 startIndex = 0, uint32 endIndex = MUSCLE_NO_LIMIT) const
   {
      if (endIndex > NumItems) endIndex = NumItems;
      for (uint32 i=startIndex; i<endIndex; i++) if (_items[i] != matchAgainst._items[i]) return false;
      return true;
   }

   /** Sets all items in the range [startIndex, endIndex) to (value).
     * @param value The value to set items to.
     * @param startIndex The first index to set.  Defaults to zero.
     * @param endIndex The last index to set, plus one.  Values that are greater than the number of items in the tuple will
     *                 be capped to (the number of items in the tuple).  Defaults to MUSCLE_NO_LIMIT.
     */
   void FillSubrange(ItemType value, uint32 startIndex = 0, uint32 endIndex = MUSCLE_NO_LIMIT)
   {
      if (endIndex > NumItems) endIndex = NumItems;
      for (uint32 i=startIndex; i<endIndex; i++) _items[i] = value;
   }

   /** Replaces all instances of (replaceMe) with (withMe)
     * @param replaceMe Value to be replaced
     * @param withMe Value to replace instances of (replaceMe) with.
     * @param startIndex The first index to process.  Defaults to zero.
     * @param endIndex The last index to process, plus one.  Values that are greater than the number of items in the tuple will
     *                 be capped to (the number of items in the tuple).  Defaults to MUSCLE_NO_LIMIT.
     * @returns The number of substitutions that were made.
     */
   uint32 Replace(const ItemType & replaceMe, const ItemType & withMe, uint32 startIndex = 0, uint32 endIndex = MUSCLE_NO_LIMIT)
   {
      if ((IsItemLocatedInThisContainer(replaceMe))||(IsItemLocatedInThisContainer(withMe)))
      {
         const ItemType copyReplaceMe = replaceMe;
         const ItemType copyWithMe    = withMe;
         return Replace(copyReplaceMe, copyWithMe, startIndex, endIndex);
      }
      else
      {
         uint32 count = 0;
         if (endIndex > NumItems) endIndex = NumItems;
         for (uint32 i=startIndex; i<endIndex; i++)
         {
            if (_items[i] == replaceMe)
            {
               _items[i] = withMe;
               count++;
            }
         }
         return count;
      }
   }

   /** Sets all items in the range [startIndex, endIndex) to be equal to their counterparts in (rhs).
     * @param rhs The tuple to copy from.
     * @param startIndex The first index to set.  Defaults to zero.
     * @param endIndex The last index to set, plus one.  Values that are greater than the number of items in the tuple will
     *                 be capped to (the number of items in the tuple).  Defaults to MUSCLE_NO_LIMIT.
     */
   void CopySubrange(const Tuple & rhs, uint32 startIndex = 0, uint32 endIndex = MUSCLE_NO_LIMIT)
   {
      if (endIndex > NumItems) endIndex = NumItems;
      for (uint32 i=startIndex; i<endIndex; i++) _items[i] = rhs[i];
   }

   /** Sets all our items to their zero/default values */
   void Reset() {ItemType def = ItemType(); for (int i=0; i<NumItems; i++) _items[i] = def;}

   /** How many items in this tuple */
   MUSCLE_NODISCARD static uint32 GetNumItemsInTuple() {return NumItems;}

   /** typedef for our item type; used by the binary operators below */
   typedef ItemType TupleItemType;

   /** Convenience method -- returns a pointer to the nth item in our tuple.
     * @param which the index of the item-value to return a pointer to
     */
   MUSCLE_NODISCARD MUSCLE_NEVER_RETURNS_NULL ItemType * GetItemPointer(uint32 which) {return &_items[which];}

   /** Convenience method -- returns a read-only pointer to the nth item in our tuple.
     * @param which the index of the item-value to return a pointer to
     */
   MUSCLE_NODISCARD MUSCLE_NEVER_RETURNS_NULL const ItemType * GetItemPointer(uint32 which) const {return &_items[which];}

   /** Returns a hash code for this Tuple.  Implementing this allows Tuples to be used as keys in Hashtables. */
   MUSCLE_NODISCARD uint32 HashCode() const {return CalculateHashCode(_items);}

   /** Returns a checksum for this Tuple. */
   MUSCLE_NODISCARD uint32 CalculateChecksum() const
   {
      uint32 ret = 0;
      for (uint32 i=0; i<NumItems; i++) ret += (i+1)*CalculatePODChecksum((*this)[i]);
      return ret;
   }

private:
   /** Shifts the values of the indices left (numPlaces) spaces.  Blanks are filled in on the right. */
   void ShiftValuesLeft(int numPlaces)
   {
      if (numPlaces > 0)
      {
         const ItemType def = ItemType();
         int i=0, j=numPlaces;
         for (; j<NumItems; ++i, ++j) _items[i] = _items[j];
         for (; i<NumItems; ++i)      _items[i] = def;
      }
      else if (numPlaces < 0) ShiftValuesRight(-numPlaces);
   }

   /** Shifts the values of the indices right (numPlaces) spaces.  Blanks are filled in on the left. */
   void ShiftValuesRight(int numPlaces)
   {
      if (numPlaces > 0)
      {
         const ItemType def = ItemType();
         int i=NumItems-1, j=(NumItems-numPlaces)-1;
         for(; j>=0; --i, --j) _items[i] = _items[j];
         for(; i>=0; --i)      _items[i] = def;
      }
      else if (numPlaces < 0) ShiftValuesLeft(-numPlaces);
   }

   /** Returns true iff the specified item is physically located inside this Tuple's internal array.
     * @param val the item to check the position of
     */
   MUSCLE_NODISCARD bool IsItemLocatedInThisContainer(const ItemType & val) const {return ((uintptr)((&val)-_items) < (uintptr)NumItems);}

private:
   ItemType _items[NumItems];
};

template <int N,class T> inline const Tuple<N,T> operator -  (const Tuple<N,T> & lhs)                {Tuple<N,T> ret(lhs); ret  -= lhs+lhs;      return ret;}
template <int N,class T> inline const Tuple<N,T> operator +  (const Tuple<N,T> & lhs, const T & rhs) {Tuple<N,T> ret(lhs); ret  += rhs;          return ret;}
template <int N,class T> inline const Tuple<N,T> operator -  (const Tuple<N,T> & lhs, const T & rhs) {Tuple<N,T> ret(lhs); ret  -= rhs;          return ret;}
template <int N,class T> inline const Tuple<N,T> operator +  (const T & lhs, const Tuple<N,T> & rhs) {Tuple<N,T> ret(lhs); ret  += rhs;          return ret;}
template <int N,class T> inline const Tuple<N,T> operator -  (const T & lhs, const Tuple<N,T> & rhs) {Tuple<N,T> ret(lhs); ret  -= rhs;          return ret;}
template <int N,class T> inline const Tuple<N,T> operator +  (const Tuple<N,T> & lhs, const Tuple<N,T> & rhs) {Tuple<N,T> ret(lhs); ret  += rhs; return ret;}
template <int N,class T> inline const Tuple<N,T> operator -  (const Tuple<N,T> & lhs, const Tuple<N,T> & rhs) {Tuple<N,T> ret(lhs); ret  -= rhs; return ret;}
template <int N,class T> inline const Tuple<N,T> operator *  (const Tuple<N,T> & lhs, const T & rhs) {Tuple<N,T> ret(lhs); ret  *= rhs;          return ret;}
template <int N,class T> inline const Tuple<N,T> operator /  (const Tuple<N,T> & lhs, const T & rhs) {Tuple<N,T> ret(lhs); ret  /= rhs;          return ret;}
template <int N,class T> inline const Tuple<N,T> operator *  (const T & lhs, const Tuple<N,T> & rhs) {Tuple<N,T> ret(lhs); ret  *= rhs;          return ret;}
template <int N,class T> inline const Tuple<N,T> operator /  (const T & lhs, const Tuple<N,T> & rhs) {Tuple<N,T> ret(lhs); ret  /= rhs;          return ret;}
template <int N,class T> inline const Tuple<N,T> operator *  (const Tuple<N,T> & lhs, const Tuple<N,T> & rhs) {Tuple<N,T> ret(lhs); ret  *= rhs; return ret;}
template <int N,class T> inline const Tuple<N,T> operator /  (const Tuple<N,T> & lhs, const Tuple<N,T> & rhs) {Tuple<N,T> ret(lhs); ret  /= rhs; return ret;}

/** Declares the standard "+" operators for a Tuple class and its associated per-Item class. */
#define DECLARE_ADDITION_TUPLE_OPERATORS(C,I) \
  inline const C operator + (const C & lhs, const I & rhs) {C ret(lhs);                   ret += rhs;     return ret;} \
  inline const C operator + (const I & lhs, const C & rhs) {C ret; ret.FillSubrange(lhs); ret += rhs;     return ret;} \
  inline const C operator + (const C & lhs, const C & rhs) {C ret(lhs);                   ret += rhs;     return ret;} \
  MUSCLE_ABSORB_SEMICOLON

/** Declares the standard "-" operators for a Tuple class and its associated per-Item class. */
#define DECLARE_SUBTRACTION_TUPLE_OPERATORS(C,I) \
  inline const C operator - (const C & lhs)                {C ret(lhs);                   ret -= lhs+lhs; return ret;} \
  inline const C operator - (const C & lhs, const I & rhs) {C ret(lhs);                   ret -= rhs;     return ret;} \
  inline const C operator - (const I & lhs, const C & rhs) {C ret; ret.FillSubrange(lhs); ret -= rhs;     return ret;} \
  inline const C operator - (const C & lhs, const C & rhs) {C ret(lhs);                   ret -= rhs;     return ret;} \
  MUSCLE_ABSORB_SEMICOLON

/** Declares the standard "*" operators for a Tuple class and its associated per-Item class. */
#define DECLARE_MULTIPLICATION_TUPLE_OPERATORS(C,I) \
  inline const C operator * (const C & lhs, const I & rhs) {C ret(lhs);                   ret *= rhs;     return ret;} \
  inline const C operator * (const I & lhs, const C & rhs) {C ret; ret.FillSubrange(lhs); ret *= rhs;     return ret;} \
  inline const C operator * (const C & lhs, const C & rhs) {C ret(lhs);                   ret *= rhs;     return ret;} \
  MUSCLE_ABSORB_SEMICOLON

/** Declares the standard "/" operators for a Tuple class and its associated per-Item class. */
#define DECLARE_DIVISION_TUPLE_OPERATORS(C,I) \
  inline const C operator / (const C & lhs, const I & rhs) {C ret(lhs);                   ret /= rhs;     return ret;} \
  inline const C operator / (const I & lhs, const C & rhs) {C ret; ret.FillSubrange(lhs); ret /= rhs;     return ret;} \
  inline const C operator / (const C & lhs, const C & rhs) {C ret(lhs);                   ret /= rhs;     return ret;} \
  MUSCLE_ABSORB_SEMICOLON

/** Declares the standard ">>" and "<<" operators for a Tuple class and its associated per-Item class. */
#define DECLARE_SHIFT_TUPLE_OPERATORS(C) \
  inline const C operator >> (const C & lhs, int rhs) {C ret(lhs);                        ret >>= rhs;    return ret;} \
  inline const C operator << (const C & lhs, int rhs) {C ret(lhs);                        ret <<= rhs;    return ret;} \
  MUSCLE_ABSORB_SEMICOLON

/** Classes sublassing a Tuple class can use this macro to get the all the standard operators without having to rewrite them all by hand.
  * If anyone knows how to accomplish this without resorting to preprocessor macro hacks, I'd love to hear about it.
  */
#define DECLARE_ALL_TUPLE_OPERATORS(C,I)             \
        DECLARE_ADDITION_TUPLE_OPERATORS(C,I);       \
        DECLARE_SUBTRACTION_TUPLE_OPERATORS(C,I);    \
        DECLARE_MULTIPLICATION_TUPLE_OPERATORS(C,I); \
        DECLARE_DIVISION_TUPLE_OPERATORS(C,I);       \
        DECLARE_SHIFT_TUPLE_OPERATORS(C);            \
        MUSCLE_ABSORB_SEMICOLON

} // end namespace muscle

#endif
